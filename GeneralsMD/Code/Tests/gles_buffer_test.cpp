// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// Dynamic vertex and index buffers, on the host.  See GlesResources::Buffer.
//
// The CPU shadow is the complete image of every D3D buffer.  A partial D3DLOCK update must preserve
// the bytes outside the lock; a draw may still be reading the old GL store, so the buffer is
// re-specified and the whole CPU shadow has to be sent.  Orphaning with glBufferData(NULL) and then
// uploading only the dirty range leaves the untouched vertices undefined - the missing/corrupted
// geometry this test is about.
//
// The real GlesResources runs against a recording GLES whose buffer stores are real byte arrays, so
// "what would the next draw read" is answered from the bytes, not from a call count.

#include "GlesIndexedDraw.h"
#include "GlesResources.h"
#include "GlesState.h"
#include "PosixResources9.h"

#include <limits>
#include <stdio.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>

static int failures = 0;
static int checks = 0;

static void check(bool condition, const char *what)
{
        ++checks;
        if (!condition) {
                ++failures;
                printf("FAIL: %s\n", what);
        }
}

struct Store
{
        std::vector<unsigned char> Bytes;
        GLenum Usage;
        Store() : Usage(0) {}
};

static std::map<GLuint, Store> Stores;
static GLuint CurrentArray = 0;
static GLuint CurrentElement = 0;
static GLuint NextName = 300;
static unsigned WholeUploads = 0;
static unsigned SubUploads = 0;
static unsigned DeleteCount = 0;
static GLenum LastUsage = 0;
static GLenum NextError = GL_NO_ERROR;
static bool FailGenBuffers = false;
static bool FailNextBufferData = false;
static bool FailNextBufferSubData = false;
static bool OutOfBounds = false;

static void Stub_GenBuffers(GLsizei count, GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = FailGenBuffers ? 0 : NextName++;
        }
        if (FailGenBuffers) {
                NextError = GL_OUT_OF_MEMORY;
        }
}

static void Stub_BindBuffer(GLenum target, GLuint name)
{
        if (target == GL_ARRAY_BUFFER) {
                CurrentArray = name;
        } else if (target == GL_ELEMENT_ARRAY_BUFFER) {
                CurrentElement = name;
        }
}

static GLuint Bound(GLenum target)
{
        return target == GL_ARRAY_BUFFER ? CurrentArray : CurrentElement;
}

static void Stub_BufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
        if (FailNextBufferData) {
                FailNextBufferData = false;
                NextError = GL_INVALID_OPERATION;
                return;
        }
        Store &store = Stores[Bound(target)];
        store.Bytes.assign((size_t)size, 0xCD);
        if (data != NULL && size > 0) {
                memcpy(&store.Bytes[0], data, (size_t)size);
        }
        store.Usage = usage;
        LastUsage = usage;
        ++WholeUploads;
}

static void Stub_BufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
{
        if (FailNextBufferSubData) {
                FailNextBufferSubData = false;
                NextError = GL_INVALID_OPERATION;
                return;
        }
        Store &store = Stores[Bound(target)];
        if (offset < 0 || size < 0 || (size_t)offset + (size_t)size > store.Bytes.size()) {
                OutOfBounds = true;
                return;
        }
        if (data != NULL && size > 0) {
                memcpy(&store.Bytes[(size_t)offset], data, (size_t)size);
        }
        ++SubUploads;
}

// glMapBufferRange/glUnmapBuffer: the mapped bytes land in the store at unmap, like a driver.
static unsigned MapWrites = 0;
static GLbitfield LastMapFlags = 0;
static GLintptr MappedOffset = 0;
static GLenum MappedTarget = 0;
static std::vector<unsigned char> Mapped;

static void *Stub_MapBufferRange(GLenum target, GLintptr offset, GLsizeiptr size, GLbitfield flags)
{
        Store &store = Stores[Bound(target)];
        if (offset < 0 || size <= 0 || (size_t)offset + (size_t)size > store.Bytes.size()) {
                OutOfBounds = true;
                return NULL;
        }
        LastMapFlags = flags;
        MappedOffset = offset;
        MappedTarget = target;
        Mapped.assign((size_t)size, 0);
        return &Mapped[0];
}

static GLboolean Stub_UnmapBuffer(GLenum target)
{
        Store &store = Stores[Bound(target)];
        if (target != MappedTarget || Mapped.empty()) {
                return GL_FALSE;
        }
        memcpy(&store.Bytes[(size_t)MappedOffset], &Mapped[0], Mapped.size());
        Mapped.clear();
        ++MapWrites;
        return GL_TRUE;
}

static void Stub_DeleteBuffers(GLsizei count, const GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                DeleteCount += names[i] != 0 ? 1u : 0u;
        }
}

static const GLubyte *Stub_GetString(GLenum) { return (const GLubyte *)""; }
static GLenum Stub_GetError()
{
        const GLenum error = NextError;
        NextError = GL_NO_ERROR;
        return error;
}

static void Stub_Any() {}

static GlesApi Make_Api()
{
        GlesApi api;
        void (**slots)() = reinterpret_cast<void (**)()>(&api);
        const size_t slots_count = sizeof(GlesApi) / sizeof(void (*)());
        for (size_t i = 0; i < slots_count; ++i) {
                slots[i] = &Stub_Any;
        }
        api.GetString = &Stub_GetString;
        api.GetError = &Stub_GetError;
        api.GenBuffers = &Stub_GenBuffers;
        api.BindBuffer = &Stub_BindBuffer;
        api.BufferData = &Stub_BufferData;
        api.BufferSubData = &Stub_BufferSubData;
        api.DeleteBuffers = &Stub_DeleteBuffers;
        // Optional entry points start absent, as on a driver that does not export them; the
        // NOOVERWRITE test installs the map stubs itself.
        api.MapBufferRange = NULL;
        api.UnmapBuffer = NULL;
        api.BindBufferRange = NULL;
        return api;
}

static Gles_Owner Owner_Of(PosixVertexBuffer9 &buffer)
{
        return Gles_Owner(dynamic_cast<const void *>(&buffer), buffer.lifetime());
}

static PosixVertexBuffer9 *Make_Vertex_Buffer(unsigned length, RenderUInt32 usage)
{
        return PosixVertexBuffer9::create(length, usage, 0, D3DPOOL_MANAGED);
}

static void Fill_Flags(PosixVertexBuffer9 &buffer, unsigned offset, unsigned size, unsigned char value,
        RenderUInt32 flags)
{
        void *pixels = NULL;
        if (buffer.Lock(offset, size, &pixels, flags) != D3D_OK || pixels == NULL) {
                check(false, "a vertex buffer lock succeeded");
                return;
        }
        memset(pixels, value, size != 0 ? size : buffer.storage().length());
        buffer.Unlock();
}

static void Fill(PosixVertexBuffer9 &buffer, unsigned offset, unsigned size, unsigned char value)
{
        Fill_Flags(buffer, offset, size, value, 0);
}

static GLuint Upload(GlesResources &resources, PosixVertexBuffer9 &buffer, GLenum usage)
{
        return resources.Buffer(buffer.storage(), GL_ARRAY_BUFFER, Owner_Of(buffer), usage);
}

static bool Bytes_Are(const Store &store, unsigned begin, unsigned end, unsigned char value)
{
        if (end > store.Bytes.size()) {
                return false;
        }
        for (unsigned i = begin; i < end; ++i) {
                if (store.Bytes[i] != value) {
                        return false;
                }
        }
        return true;
}

static void Test_Ranges()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        GlesResources::BufferRange range;
        std::string refusal;

        check(resources.Buffer_Vertex_Range(64, 0, 16, 0, 4, range, refusal), "a complete vertex range is valid");
        check(range.Begin == 0 && range.End == 64, "the vertex range covers the draw");
        check(resources.Buffer_Vertex_Range(64, 8, 16, 1, 2, range, refusal),
                "a stream offset plus first vertex is included");
        check(range.Begin == 24 && range.End == 56, "the range starts at the stream offset");
        check(!resources.Buffer_Vertex_Range(64, 0, 16, 1, 4, range, refusal),
                "a vertex range past the buffer is refused");
        check(!resources.Buffer_Vertex_Range(64, 65, 16, 0, 1, range, refusal),
                "a stream offset past the buffer is refused");
        check(!resources.Buffer_Vertex_Range(64, 0, 0, 0, 1, range, refusal),
                "a zero stride is refused");
        check(!resources.Buffer_Vertex_Range(64, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 1, range, refusal),
                "overflowing vertex arithmetic is refused");

        check(resources.Buffer_Index_Range(64, 2, 0, 32, range, refusal), "a complete index range is valid");
        check(range.Begin == 0 && range.End == 64, "the index range covers the draw");
        check(resources.Buffer_Index_Range(64, 4, 4, 12, range, refusal), "index32 offsets are in bytes");
        check(range.Begin == 16 && range.End == 64, "the index32 byte offset is correct");
        check(!resources.Buffer_Index_Range(64, 2, 1, 32, range, refusal),
                "an index range past the buffer is refused");
        check(!resources.Buffer_Index_Range(64, 3, 0, 1, range, refusal),
                "an unsupported index element size is refused");
}

static void Test_Partial_Update_Preserves_Untouched_Bytes()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        PosixVertexBuffer9 *buffer = Make_Vertex_Buffer(64, D3DUSAGE_WRITEONLY);
        check(buffer != NULL, "a 64-byte vertex buffer was made");
        if (buffer == NULL) {
                return;
        }

        Fill(*buffer, 0, 0, 0x11);
        const GLuint name = Upload(resources, *buffer, GL_STATIC_DRAW);
        check(name != 0, "the first full upload made a buffer");
        check(WholeUploads == 1 && SubUploads == 0, "the first upload is a whole-store upload");
        check(LastUsage == GL_STATIC_DRAW, "a non-dynamic buffer asks for GL_STATIC_DRAW");
        check(Bytes_Are(Stores[name], 0, 64, 0x11), "the first upload carries every byte");

        // No draw has referenced the store: a partial update can be written in place.
        WholeUploads = SubUploads = 0;
        Fill(*buffer, 4, 4, 0x22);
        check(Upload(resources, *buffer, GL_STATIC_DRAW) == name, "the in-place partial update reuses the name");
        check(WholeUploads == 0 && SubUploads == 1, "a partial update before a draw is glBufferSubData");
        check(!OutOfBounds, "the partial update stays inside the store");
        check(Bytes_Are(Stores[name], 0, 4, 0x11) && Bytes_Are(Stores[name], 4, 8, 0x22)
                        && Bytes_Are(Stores[name], 8, 64, 0x11),
                "the in-place update preserves the untouched vertices");

        // The draw has read the store.  The next partial update has to orphan, but the new store
        // must contain the whole CPU shadow, not only the dirty bytes.
        resources.Mark_Referenced(buffer->storage());
        WholeUploads = SubUploads = 0;
        Fill(*buffer, 8, 4, 0x33);
        check(Upload(resources, *buffer, GL_STATIC_DRAW) == name, "the referenced update reuses the name");
        check(WholeUploads == 1 && SubUploads == 0, "a referenced partial update re-specifies the store");
        check(Bytes_Are(Stores[name], 0, 4, 0x11) && Bytes_Are(Stores[name], 4, 8, 0x22)
                        && Bytes_Are(Stores[name], 8, 12, 0x33) && Bytes_Are(Stores[name], 12, 64, 0x11),
                "the orphaned store carries the whole shadow, not just the dirty range");

        // A discard lock is a whole-store update even when the caller wrote only one field.
        resources.Mark_Referenced(buffer->storage());
        void *discarded = NULL;
        check(buffer->Lock(0, 0, &discarded, D3DLOCK_DISCARD) == D3D_OK, "a discard lock succeeds");
        if (discarded != NULL) {
                memset(discarded, 0x44, 64);
        }
        buffer->Unlock();
        WholeUploads = SubUploads = 0;
        check(Upload(resources, *buffer, GL_STATIC_DRAW) == name, "the discard update reuses the name");
        check(WholeUploads == 1 && SubUploads == 0, "a discard update re-specifies the whole store");
        check(Bytes_Are(Stores[name], 0, 64, 0x44), "the discarded store contains the new image");

        // NOOVERWRITE is the caller's promise that the dirty range is not in flight, so a referenced
        // buffer may still be updated in place instead of being re-specified.
        resources.Mark_Referenced(buffer->storage());
        WholeUploads = SubUploads = 0;
        Fill_Flags(*buffer, 16, 4, 0x55, D3DLOCK_NOOVERWRITE);
        check(Upload(resources, *buffer, GL_STATIC_DRAW) == name, "the no-overwrite update reuses the name");
        check(WholeUploads == 0 && SubUploads == 1,
                "a referenced no-overwrite update is still glBufferSubData");
        check(Bytes_Are(Stores[name], 16, 20, 0x55) && Bytes_Are(Stores[name], 12, 16, 0x44)
                        && Bytes_Are(Stores[name], 20, 64, 0x44),
                "and it changes only the promised range");

        buffer->Release();
        resources.Collect_Dead();
}

// D3DLOCK_NOOVERWRITE is the promise GL_MAP_UNSYNCHRONIZED_BIT asks for.  With the map entry points
// present the append must go through an unsynchronized map, never glBufferSubData (which makes a
// tiled driver flush or copy the whole store on every draw) and never a whole re-specification.
static void Test_NoOverwrite_Uses_Unsynchronized_Map()
{
        GlesApi api = Make_Api();
        api.MapBufferRange = &Stub_MapBufferRange;
        api.UnmapBuffer = &Stub_UnmapBuffer;
        GlesState state(api);
        GlesResources resources(api, state);
        PosixVertexBuffer9 *buffer = Make_Vertex_Buffer(64, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY);
        Fill_Flags(*buffer, 0, 64, 0x11, D3DLOCK_DISCARD);
        const GLuint name = Upload(resources, *buffer, GL_DYNAMIC_DRAW);
        check(name != 0, "the dynamic buffer was stored");
        for (unsigned append = 0; append < 4; ++append) {
                resources.Mark_Referenced(buffer->storage());
                WholeUploads = SubUploads = MapWrites = 0;
                LastMapFlags = 0;
                Fill_Flags(*buffer, 16 * append, 16, (unsigned char)(0x20 + append), D3DLOCK_NOOVERWRITE);
                check(Upload(resources, *buffer, GL_DYNAMIC_DRAW) == name, "the append keeps the name");
                check(MapWrites == 1 && SubUploads == 0 && WholeUploads == 0,
                        "a no-overwrite append is one unsynchronized map write");
                check((LastMapFlags & GL_MAP_UNSYNCHRONIZED_BIT) != 0 && (LastMapFlags & GL_MAP_WRITE_BIT) != 0
                                && (LastMapFlags & GL_MAP_INVALIDATE_BUFFER_BIT) == 0,
                        "the map is write + unsynchronized and never invalidates the whole store");
                check(Bytes_Are(Stores[name], 16 * append, 16 * append + 16, (unsigned char)(0x20 + append)),
                        "the appended range holds the new bytes");
        }
        check(Bytes_Are(Stores[name], 0, 16, 0x20) && Bytes_Are(Stores[name], 48, 64, 0x23),
                "earlier appends are preserved");
        check(resources.Unsynchronized_Buffer_Writes() == 4, "the registry counts the unsynchronized writes");

        // A plain lock on a referenced buffer is still a whole re-specification, never a map.
        resources.Mark_Referenced(buffer->storage());
        WholeUploads = SubUploads = MapWrites = 0;
        Fill_Flags(*buffer, 8, 4, 0x77, 0);
        check(Upload(resources, *buffer, GL_DYNAMIC_DRAW) == name, "the plain update keeps the name");
        check(WholeUploads == 1 && MapWrites == 0 && SubUploads == 0,
                "a referenced plain update re-specifies the store instead of mapping it");

        buffer->Release();
        resources.Collect_Dead();
}

static void Test_Usage_Hint_And_Upload_Failure()
{
        DeleteCount = 0;
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        PosixVertexBuffer9 *buffer = Make_Vertex_Buffer(32, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY);
        check(buffer != NULL, "a dynamic vertex buffer was made");
        if (buffer == NULL) {
                return;
        }

        Fill(*buffer, 0, 0, 0x55);
        const GLuint name = Upload(resources, *buffer, GL_STREAM_DRAW);
        check(name != 0, "the dynamic buffer uploaded");
        check(LastUsage == GL_STREAM_DRAW, "a dynamic buffer asks for GL_STREAM_DRAW");
        const GLuint old = name;

        resources.Mark_Referenced(buffer->storage());
        Fill(*buffer, 0, 4, 0x66);
        FailNextBufferData = true;
        check(Upload(resources, *buffer, GL_STREAM_DRAW) == 0, "a refused buffer upload returns 0");
        check(resources.Buffer_Failures() == 1, "the refused buffer upload is counted");
        check(DeleteCount == 1 && Stores.find(old) != Stores.end(), "the refused GL name was deleted");
        check(NextError == GL_NO_ERROR, "the injected GL error was consumed");

        // The failed store was dropped; the next bind makes a fresh name and uploads the shadow.
        WholeUploads = 0;
        const GLuint rebuilt = Upload(resources, *buffer, GL_STREAM_DRAW);
        check(rebuilt != 0 && rebuilt != old, "a failed buffer is rebuilt on the next bind");
        check(Bytes_Are(Stores[rebuilt], 0, 4, 0x66) && Bytes_Are(Stores[rebuilt], 4, 32, 0x55),
                "the rebuilt store is the intact CPU shadow");

        buffer->Release();
        resources.Collect_Dead();
}

static void Test_Identical_Dynamic_Upload()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        PosixVertexBuffer9 *buffer = Make_Vertex_Buffer(32, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY);
        check(buffer != NULL, "a dynamic buffer for the identical-content test was made");
        if (buffer == NULL) {
                return;
        }

        Fill(*buffer, 0, 0, 0x77);
        const GLuint name = Upload(resources, *buffer, GL_STREAM_DRAW);
        check(name != 0, "the dynamic buffer's first image uploaded");

        WholeUploads = SubUploads = 0;
        Fill(*buffer, 0, 0, 0x77);
        check(Upload(resources, *buffer, GL_STREAM_DRAW) == name,
                "a whole rewrite of the same bytes reuses the buffer");
        check(WholeUploads == 0 && SubUploads == 0,
                "a whole rewrite of the same bytes issues no GL store");

        WholeUploads = SubUploads = 0;
        Fill(*buffer, 4, 4, 0x77);
        check(Upload(resources, *buffer, GL_STREAM_DRAW) == name,
                "a partial rewrite of the same bytes reuses the buffer");
        check(WholeUploads == 0 && SubUploads == 0,
                "a partial rewrite of the same bytes issues no GL store");

        WholeUploads = SubUploads = 0;
        Fill(*buffer, 4, 4, 0x88);
        check(Upload(resources, *buffer, GL_STREAM_DRAW) == name,
                "a changed partial rewrite reuses the buffer");
        check(WholeUploads == 0 && SubUploads == 1,
                "a changed partial rewrite still reaches the driver");
        check(Bytes_Are(Stores[name], 4, 8, 0x88) && Bytes_Are(Stores[name], 0, 4, 0x77),
                "the changed range is written and the rest is untouched");

        buffer->Release();
        resources.Collect_Dead();
}

static void Test_Upload_Sizes()
{
        std::string refusal;
        size_t bytes = 0;
        check(GlesResources::Size_Multiply(4, 8, bytes, refusal) && bytes == 32,
                "a small buffer size multiplies");
        check(!GlesResources::Size_Multiply(std::numeric_limits<size_t>::max(), 2, bytes, refusal),
                "a size multiplication overflow is refused");

        GLsizeiptr glBytes = 0;
        check(GlesResources::Size_To_GLsizeiptr(64, glBytes, refusal) && glBytes == 64,
                "a small size converts to GLsizeiptr");
        check(!GlesResources::Size_To_GLsizeiptr(
                        (size_t)std::numeric_limits<GLsizeiptr>::max() + 1, glBytes, refusal),
                "a size past GLsizeiptr is refused");

        GLsizei count = 0;
        check(GlesResources::Size_To_GLsizei(8, count, refusal) && count == 8,
                "a small count converts to GLsizei");
        check(!GlesResources::Size_To_GLsizei(
                        (size_t)std::numeric_limits<GLsizei>::max() + 1, count, refusal),
                "a count past GLsizei is refused");
}

static void Test_GenBuffers_Failure()
{
        FailGenBuffers = true;
        WholeUploads = SubUploads = DeleteCount = 0;
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        PosixVertexBuffer9 *buffer = Make_Vertex_Buffer(64, D3DUSAGE_WRITEONLY);
        check(buffer != NULL, "a buffer for the creation-failure test was made");
        if (buffer == NULL) {
                FailGenBuffers = false;
                return;
        }
        Fill(*buffer, 0, 0, 0x71);
        check(Upload(resources, *buffer, GL_STATIC_DRAW) == 0,
                "a buffer the driver did not create is not used");
        check(resources.Buffer_Failures() == 1, "the creation failure is counted");
        check(WholeUploads == 0 && SubUploads == 0, "no store is attempted without a buffer name");
        check(buffer->storage().dirtyBegin() == 0 && buffer->storage().dirtyEnd() == 64,
                "a failed creation leaves the dirty range for the retry");

        FailGenBuffers = false;
        WholeUploads = SubUploads = 0;
        const GLuint rebuilt = Upload(resources, *buffer, GL_STATIC_DRAW);
        check(rebuilt != 0, "the next attempt creates the buffer");
        check(WholeUploads == 1 && SubUploads == 0, "the retry uploads the complete shadow");
        check(Bytes_Are(Stores[rebuilt], 0, 64, 0x71), "the retry carries the CPU data");

        buffer->Release();
        resources.Collect_Dead();
}

static void Test_Store_And_Update_Failure()
{
        DeleteCount = WholeUploads = SubUploads = 0;
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        PosixVertexBuffer9 *buffer = Make_Vertex_Buffer(64, D3DUSAGE_WRITEONLY);
        check(buffer != NULL, "a buffer for the store-failure test was made");
        if (buffer == NULL) {
                return;
        }
        Fill(*buffer, 0, 0, 0x11);
        const GLuint first = Upload(resources, *buffer, GL_STATIC_DRAW);
        check(first != 0, "the initial store succeeds");

        Fill(*buffer, 4, 4, 0x22);
        WholeUploads = SubUploads = DeleteCount = 0;
        FailNextBufferSubData = true;
        check(Upload(resources, *buffer, GL_STATIC_DRAW) == 0,
                "a failed glBufferSubData is not accepted");
        check(resources.Buffer_Failures() == 1, "the update failure is counted");
        check(DeleteCount == 1, "the name from the failed store is deleted");
        check(WholeUploads == 0 && SubUploads == 0, "the failed update did not run a second store");
        check(buffer->storage().dirtyBegin() == 4 && buffer->storage().dirtyEnd() == 8,
                "a failed update keeps the dirty range for the retry");

        WholeUploads = SubUploads = 0;
        const GLuint afterUpdate = Upload(resources, *buffer, GL_STATIC_DRAW);
        check(afterUpdate != 0 && afterUpdate != first, "the retry makes a fresh buffer");
        check(WholeUploads == 1 && SubUploads == 0, "the retry re-specifies the whole shadow");
        check(Bytes_Are(Stores[afterUpdate], 0, 4, 0x11)
                        && Bytes_Are(Stores[afterUpdate], 4, 8, 0x22)
                        && Bytes_Are(Stores[afterUpdate], 8, 64, 0x11),
                "the retry has the complete CPU image");

        resources.Mark_Referenced(buffer->storage());
        Fill(*buffer, 8, 4, 0x33);
        DeleteCount = WholeUploads = SubUploads = 0;
        FailNextBufferData = true;
        check(Upload(resources, *buffer, GL_STATIC_DRAW) == 0,
                "a failed glBufferData is not accepted");
        check(DeleteCount == 1, "the name from the failed whole store is deleted");
        check(buffer->storage().dirtyBegin() == 8 && buffer->storage().dirtyEnd() == 12,
                "a failed whole store keeps the dirty range");

        WholeUploads = SubUploads = 0;
        const GLuint afterStore = Upload(resources, *buffer, GL_STATIC_DRAW);
        check(afterStore != 0 && afterStore != afterUpdate, "the whole-store retry makes a fresh buffer");
        check(WholeUploads == 1 && SubUploads == 0, "the whole-store retry uploads the shadow");
        check(Bytes_Are(Stores[afterStore], 0, 4, 0x11)
                        && Bytes_Are(Stores[afterStore], 4, 8, 0x22)
                        && Bytes_Are(Stores[afterStore], 8, 12, 0x33)
                        && Bytes_Are(Stores[afterStore], 12, 64, 0x11),
                "the whole-store retry has the latest CPU image");

        buffer->Release();
        resources.Collect_Dead();
}

static void Test_Zero_Length()
{
        WholeUploads = SubUploads = 0;
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        PosixBufferStorage storage;
        const GLuint name = resources.Buffer(storage, GL_ARRAY_BUFFER, Gles_Owner(), GL_DYNAMIC_DRAW);
        check(name != 0, "a zero-length buffer still has a GL name");
        check(WholeUploads == 1 && SubUploads == 0, "zero length is one empty whole store");
        check(Stores[name].Bytes.empty(), "the zero-length store has no bytes");
}

static void Test_Index_Scan_And_BaseVertex()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        std::string refusal;
        GlesIndexedDraw::IndexScan scan;
        std::vector<unsigned> rewritten;

        const uint16_t shortIndices[] = { 0, 2, 1, 3 };
        check(GlesIndexedDraw::Scan_Indices((const uint8_t *)shortIndices, sizeof(shortIndices), 2, 0, 3, 0,
                        scan, refusal, &rewritten),
                "a 16-bit index range scans");
        check(scan.Valid && scan.MinVertex == 0 && scan.MaxVertex == 2, "the scan reports the actual vertex range");
        check(rewritten == std::vector<unsigned>({ 0, 2, 1 }), "the fallback keeps the source order");
        check(shortIndices[0] == 0 && shortIndices[1] == 2 && shortIndices[2] == 1,
                "scanning does not modify the original index buffer");

        const uint32_t offsetIndices[] = { 99, 7, 8, 9 };
        check(GlesIndexedDraw::Scan_Indices((const uint8_t *)offsetIndices, sizeof(offsetIndices), 4, 1, 2, 0,
                        scan, refusal, &rewritten),
                "a 32-bit index scan honours StartIndex");
        check(scan.MinVertex == 7 && scan.MaxVertex == 8, "the scan skips indices before StartIndex");
        check(rewritten == std::vector<unsigned>({ 7, 8 }), "the fallback starts at StartIndex");

        const uint32_t positiveBase[] = { 1, 2, 3 };
        check(GlesIndexedDraw::Scan_Indices((const uint8_t *)positiveBase, sizeof(positiveBase), 4, 0, 3, 5,
                        scan, refusal, &rewritten),
                "a positive BaseVertex is applied once");
        check(scan.MinVertex == 6 && scan.MaxVertex == 8, "the scan reports the BaseVertex-adjusted range");
        check(rewritten == std::vector<unsigned>({ 6, 7, 8 }), "the fallback stores the adjusted indices");

        const uint16_t shortBase[] = { 1, 2 };
        check(GlesIndexedDraw::Scan_Indices((const uint8_t *)shortBase, sizeof(shortBase), 2, 0, 2, 70000,
                        scan, refusal, &rewritten),
                "a 16-bit index list can be promoted past 65535 by BaseVertex");
        check(rewritten == std::vector<unsigned>({ 70001, 70002 }),
                "the 16-bit fallback is widened to 32-bit values");

        const uint32_t negativeBase[] = { 5, 6 };
        check(GlesIndexedDraw::Scan_Indices((const uint8_t *)negativeBase, sizeof(negativeBase), 4, 0, 2, -3,
                        scan, refusal, &rewritten),
                "a negative BaseVertex is valid when every final vertex stays non-negative");
        check(scan.MinVertex == 2 && scan.MaxVertex == 3, "the negative base range is correct");

        const uint32_t belowZero[] = { 1 };
        check(!GlesIndexedDraw::Scan_Indices((const uint8_t *)belowZero, sizeof(belowZero), 4, 0, 1, -5,
                        scan, refusal, &rewritten),
                "a negative final vertex is refused");
        check(scan.InvalidIndex == 1 && scan.InvalidFinalVertex == -4, "the refusal names the invalid final vertex");

        const uint32_t above32[] = { 0xFFFFFFFFu };
        check(!GlesIndexedDraw::Scan_Indices((const uint8_t *)above32, sizeof(above32), 4, 0, 1, 1,
                        scan, refusal, &rewritten),
                "a final vertex wider than 32 bits is refused");
        check(scan.InvalidFinalVertex == 0x100000000ll, "the wide final vertex is reported");
        check(!refusal.empty(), "the wide-index refusal names its reason");

        check(GlesIndexedDraw::Scan_Indices(NULL, 0, 4, 0, 0, 0, scan, refusal, &rewritten),
                "a zero-index range is valid");
        check(rewritten.empty(), "a zero-index fallback is empty");

        const uint32_t rangeIndices[] = { 0, 1, 2 };
        check(!GlesIndexedDraw::Scan_Indices((const uint8_t *)rangeIndices, sizeof(rangeIndices), 4, 0, 4, 0,
                        scan, refusal, &rewritten),
                "an index count past the buffer is refused");
        check(!GlesIndexedDraw::Scan_Indices((const uint8_t *)rangeIndices, sizeof(rangeIndices), 4, 3, 1, 0,
                        scan, refusal, &rewritten),
                "a StartIndex at the end of the buffer is refused");
        check(!GlesIndexedDraw::Scan_Indices((const uint8_t *)rangeIndices, sizeof(rangeIndices), 3, 0, 1, 0,
                        scan, refusal, &rewritten),
                "an unsupported index element size is refused");

        const std::vector<unsigned> source({ 10, 11, 12 });
        std::vector<unsigned> adjusted;
        check(GlesIndexedDraw::Add_Base_Vertex(source, 5, adjusted, refusal), "a reordered list takes a BaseVertex");
        check(adjusted == std::vector<unsigned>({ 15, 16, 17 }), "the adjusted list is correct");
        check(source == std::vector<unsigned>({ 10, 11, 12 }), "the original reordered list is unchanged");
        check(!GlesIndexedDraw::Add_Base_Vertex(source, -11, adjusted, refusal),
                "a negative adjusted index is refused");
        const std::vector<unsigned> highSource({ 0xFFFFFFFFu });
        check(!GlesIndexedDraw::Add_Base_Vertex(highSource, 1, adjusted, refusal),
                "an adjusted index wider than 32 bits is refused");

        GlesResources::BufferRange range;
        check(resources.Buffer_Vertex_Range(64, 0, 16, 0, 3, range, refusal),
                "the scanned vertex range fits its buffer");
        check(!resources.Buffer_Vertex_Range(64, 0, 16, 0, 5, range, refusal),
                "a scanned vertex range past its buffer is refused");
}

static void Test_Storage_Lock_Bounds()
{
        PosixBufferStorage storage;
        check(storage.create(16), "a 16-byte storage was made");
        void *pixels = NULL;
        check(storage.lock(0, 0, &pixels, 0) == D3D_OK && pixels != NULL, "a whole lock succeeds");
        check(storage.lockCount() == 1, "a lock is counted");
        check(storage.dirtyBegin() == 0 && storage.dirtyEnd() == 16, "a whole lock dirties the whole buffer");
        check(storage.unlock() == D3D_OK && storage.lockCount() == 0, "an unlock is counted");
        storage.clear_dirty();

        check(storage.lock(4, 8, &pixels, 0) == D3D_OK, "a partial lock succeeds");
        check(storage.dirtyBegin() == 4 && storage.dirtyEnd() == 12, "a partial lock records its range");
        storage.unlock();
        storage.clear_dirty();

        check(storage.lock(17, 0, &pixels, 0) == D3DERR_INVALIDCALL, "an offset past the buffer is refused");
        check(storage.lock(16, 1, &pixels, 0) == D3DERR_INVALIDCALL, "a size past the buffer is refused");
        check(storage.unlock() == D3DERR_INVALIDCALL, "an unmatched unlock is refused");
}

int main()
{
        Test_Ranges();
        Test_Partial_Update_Preserves_Untouched_Bytes();
        Test_Usage_Hint_And_Upload_Failure();
        Test_NoOverwrite_Uses_Unsynchronized_Map();
        Test_Identical_Dynamic_Upload();
        Test_Upload_Sizes();
        Test_GenBuffers_Failure();
        Test_Store_And_Update_Failure();
        Test_Zero_Length();
        Test_Index_Scan_And_BaseVertex();
        Test_Storage_Lock_Bounds();

        if (failures != 0) {
                printf("FAILED: %d of %d checks\n", failures, checks);
                return 1;
        }
        printf("OK %d checks passed\n", checks);
        return 0;
}
