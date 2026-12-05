/*
**	Copyright 2026 İlyas Akın
**	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// FILE: PosixResources9.h ////////////////////////////////////////////////////////////////////////
// Desc:   The Direct3D 9 resources off Windows, in memory (decision 7, phase A2).
///////////////////////////////////////////////////////////////////////////////////////////////////

/* Textures (2D, cube, volume), their surfaces and volumes, standalone surfaces (render targets, depth
	 surfaces, offscreen plain ones), and vertex and index buffers, all held in memory.  The device's
	 resource methods (PosixDevice9Resources.cpp) make them; A3's draw reads them, and each image and
	 buffer counts its writes (version()) so the draw knows when an upload is stale.

	 The rules are Direct3D 9's, where the renderer can see them:
	 - A format's storage is its block layout: 1x1 blocks of its pixel size, 2x1 for the packed YUV
		 formats, 4x4 for DXT1 (8 bytes) and DXT2-5 (16).  Compressed data is kept compressed.  A row
		 pitch is one row of blocks, with no padding: the renderer always steps by the pitch it is given.
	 - A level count of 0 means the full chain down to 1x1; AUTOGENMIPMAP exposes one level.
	 - A lock gives the address of the rectangle (or box) asked for, which for a block format must lie
		 on block boundaries.  Locking a locked image, or unlocking an unlocked one, is D3DERR_INVALIDCALL.
		 A buffer may be locked more than once, as D3D9 allows, and needs as many unlocks.
	 - Reference counts are COM's: a texture's surfaces and volumes have no count of their own, and
		 AddRef or Release on one counts on the texture, so a surface keeps its texture alive.
		 GetSurfaceLevel and GetContainer AddRef what they hand back.

	 Nothing here draws, and nothing needs a window or a GPU. */

#pragma once

#ifndef POSIXRESOURCES9_H
#define POSIXRESOURCES9_H

#include "Platform/D3D9Posix.h"
#include "PosixDevice9.h"		// PosixRefCounted, the device's COM counting
#include "PosixImage.h"		// PosixImage, PosixFormatLayout, posixMipSize

#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <vector>

/** Called with the object's address as a texture (2D, cube, volume), a standalone surface, or a vertex or
	* index buffer is destroyed, first thing in its destructor, on whatever thread drops the last reference
	* (the texture loader's included).  A3c drops that object's GPU copy by it, using the address only as a
	* key.  Null (the default, and headless) calls nothing. */
extern void (*posixResourceDestroyed)( const void *resource );

/** A resource's lifetime: a number no two resources share, given when the object is made.  A destruction
        * notification carries it, so a record can say which object died rather than which address it used - the
        * allocator hands an address out again, and a backend that keyed on the address alone could delete a
        * newer resource that happened to land where an older one had been. */
typedef uint64_t PosixResourceLifetime;

/** The next lifetime: unique for the life of the process, never 0. */
PosixResourceLifetime posixResourceNextLifetime();

/** A listener for resource destruction.  Both the hook above and every listener hear about a destruction
        * exactly once; a listener is not called with anything else, and the order between them is not defined.
        *
        * This single-slot hook is kept for the backend that owns it (SdlResourceMirrors); a second consumer
        * must not overwrite it.  PosixResource_Listen takes any number of listeners beside it, so two backends
        * can both hear about a destruction without one switching the other off.
        *
        * A notification is delivered on whatever thread dropped the last reference, from inside the
        * destructor, and must be cheap and must not touch the GPU: record the identity and return.  A listener
        * must also not register or unregister inside the callback, which is delivered with the registry's lock
        * held (that is what makes unregistering wait for a delivery in flight). */
class PosixResourceListener
{
public:
        virtual ~PosixResourceListener() {}
        /** `identity` is the destroyed object's complete-object address and `type` is what it was: a texture, a
                * standalone surface, a vertex or index buffer.  A texture's level surfaces are not announced on
                * their own; their texture's notification covers them. */
        virtual void Resource_Destroyed( const void *identity, D3DRESOURCETYPE type,
		PosixResourceLifetime lifetime ) = 0;
};

/** Registers a listener.  False if it already is one (a listener hears a destruction once, never twice). */
bool PosixResource_Listen( PosixResourceListener *listener );
/** Unregisters a listener, waiting for a delivery in flight to finish.  Unregistering one that is not
        registered does nothing.  Other listeners, and the hook, are untouched. */
void PosixResource_Unlisten( PosixResourceListener *listener );

/** COM's "no such interface", which GetContainer answers for a container that is not the one asked for. */
#define POSIX_D3D_NOINTERFACE			((RenderResult)0x80004002u)

//-------------------------------------------------------------------------------------------------

/** The resource properties every resource keeps. */
struct PosixResourceInfo
{
	RenderUInt32 usage;
	D3DPOOL pool;
	RenderUInt32 priority;
};

//-------------------------------------------------------------------------------------------------

class PosixTexture9;
class PosixCubeTexture9;

/** A surface: standalone (a render target, a depth surface, an offscreen plain surface), with its
	* own image and count, or a level of a texture or cube face, whose image and count are the
	* texture's. */
class PosixSurface9 : public IDirect3DSurface9
{
public:
	/** A standalone surface.  Returns NULL if the image cannot be made. */
	static PosixSurface9 *createStandalone( unsigned int width, unsigned int height, D3DFORMAT format,
		RenderUInt32 usage, D3DPOOL pool, D3DMULTISAMPLE_TYPE multisample, RenderUInt32 quality );
	/** A texture's level: the texture owns the image and holds this object until it goes. */
	PosixSurface9( IDirect3DBaseTexture9 *container, D3DRESOURCETYPE containerType, PosixImage *image,
		const PosixResourceInfo &info, PosixResourceLifetime containerLifetime );

	virtual uint32_t AddRef();
	virtual uint32_t Release();
	virtual RenderUInt32 SetPriority( RenderUInt32 priority );
	virtual RenderUInt32 GetPriority();
	virtual D3DRESOURCETYPE GetType();
	virtual RenderResult GetContainer( const D3D9PosixGuid &riid, void **container );
	virtual RenderResult GetDesc( D3DSURFACE_DESC *desc );
	virtual RenderResult LockRect( D3DLOCKED_RECT *locked, const RenderRect *rect, RenderUInt32 flags );
	virtual RenderResult UnlockRect();

	/** The pixels, for the device's copies and fills. */
	PosixImage &image() { return *m_image; }
	/** This surface's own lifetime: for a standalone surface, what its notification carries; for a level
		* surface, a number no backend uses (its texture's lifetime is the one that matters). */
		PosixResourceLifetime lifetime() const { return m_lifetime; }
	/** The lifetime of the texture this surface is a level of, 0 for a standalone surface.  A level surface
		* belongs to its texture, so its GPU objects are released by the texture's notification. */
		PosixResourceLifetime containerLifetime() const { return m_containerLifetime; }
	/** The texture this surface is a level of, NULL for a standalone surface.  A backend ties the GPU
		objects made from a level surface to this texture, because a level surface is not announced on its
		own: its texture's destruction is the event. */
	IDirect3DBaseTexture9 *container() const { return m_container; }
	/** Deletes a texture-owned surface; only its texture calls this. */
	void destroyOwned() { delete this; }

protected:
	virtual ~PosixSurface9();

private:
	PosixSurface9();

	PosixResourceLifetime m_lifetime;
	PosixResourceLifetime m_containerLifetime;

	IDirect3DBaseTexture9 *m_container;		///< NULL for a standalone surface
	D3DRESOURCETYPE m_containerType;
	PosixImage *m_image;
	PosixImage m_ownImage;								///< a standalone surface's pixels
	PosixResourceInfo m_info;
	D3DMULTISAMPLE_TYPE m_multisample;
	RenderUInt32 m_multisampleQuality;
	std::atomic<uint32_t> m_references;		///< a standalone surface's own count
};

/** A 2D texture and its mip chain. */
class PosixTexture9 : public PosixRefCounted<IDirect3DTexture9>
{
public:
	/** Returns NULL if the format has no layout or memory runs out. */
	static PosixTexture9 *create( unsigned int width, unsigned int height, unsigned int levels,
		RenderUInt32 usage, D3DFORMAT format, D3DPOOL pool );

	virtual RenderUInt32 SetPriority( RenderUInt32 priority );
	virtual RenderUInt32 GetPriority();
	virtual D3DRESOURCETYPE GetType();
	virtual RenderUInt32 SetLOD( RenderUInt32 lod );
	virtual RenderUInt32 GetLOD();
	virtual RenderUInt32 GetLevelCount();
	virtual RenderResult GetLevelDesc( unsigned int level, D3DSURFACE_DESC *desc );
	virtual RenderResult GetSurfaceLevel( unsigned int level, IDirect3DSurface9 **surface );
	virtual RenderResult LockRect( unsigned int level, D3DLOCKED_RECT *locked, const RenderRect *rect, RenderUInt32 flags );
	virtual RenderResult UnlockRect( unsigned int level );
	virtual RenderResult AddDirtyRect( const RenderRect *dirty );

	PosixImage &level( unsigned int index ) { return m_levels[index]; }
		PosixResourceLifetime lifetime() const { return m_lifetime; }
	unsigned int levelCount() const { return (unsigned int)m_levels.size(); }
	RenderUInt32 usage() const { return m_info.usage; }
	D3DFORMAT format() const { return m_levels.empty() ? D3DFMT_UNKNOWN : m_levels[0].format(); }

protected:
	virtual ~PosixTexture9();

private:
	PosixTexture9();

	std::vector<PosixImage> m_levels;
	std::vector<PosixSurface9 *> m_surfaces;	///< made on first GetSurfaceLevel
		PosixResourceLifetime m_lifetime;
	PosixResourceInfo m_info;
	RenderUInt32 m_lod;
};

/** A cube texture: six faces, each with the same mip chain. */
class PosixCubeTexture9 : public PosixRefCounted<IDirect3DCubeTexture9>
{
public:
	static PosixCubeTexture9 *create( unsigned int edge, unsigned int levels, RenderUInt32 usage,
		D3DFORMAT format, D3DPOOL pool );

	virtual RenderUInt32 SetPriority( RenderUInt32 priority );
	virtual RenderUInt32 GetPriority();
	virtual D3DRESOURCETYPE GetType();
	virtual RenderUInt32 SetLOD( RenderUInt32 lod );
	virtual RenderUInt32 GetLOD();
	virtual RenderUInt32 GetLevelCount();
	virtual RenderResult GetLevelDesc( unsigned int level, D3DSURFACE_DESC *desc );
	virtual RenderResult GetCubeMapSurface( D3DCUBEMAP_FACES face, unsigned int level, IDirect3DSurface9 **surface );
	virtual RenderResult LockRect( D3DCUBEMAP_FACES face, unsigned int level, D3DLOCKED_RECT *locked,
		const RenderRect *rect, RenderUInt32 flags );
	virtual RenderResult UnlockRect( D3DCUBEMAP_FACES face, unsigned int level );
	virtual RenderResult AddDirtyRect( D3DCUBEMAP_FACES face, const RenderRect *dirty );

	PosixImage *image( unsigned int face, unsigned int level );
		PosixResourceLifetime lifetime() const { return m_lifetime; }
	unsigned int levelCount() const { return m_levelCount; }

protected:
	virtual ~PosixCubeTexture9();

private:
	PosixCubeTexture9();

	PosixResourceLifetime m_lifetime;
	unsigned int m_levelCount;
	std::vector<PosixImage> m_images;					///< face-major: face * levels + level
	std::vector<PosixSurface9 *> m_surfaces;
	PosixResourceInfo m_info;
	RenderUInt32 m_lod;
};

class PosixVolumeTexture9;

/** A volume texture's level; its count is the texture's. */
class PosixVolume9 : public IDirect3DVolume9
{
public:
	PosixVolume9( PosixVolumeTexture9 *container, PosixImage *image, const PosixResourceInfo &info );

	virtual uint32_t AddRef();
	virtual uint32_t Release();
	virtual RenderResult GetDesc( D3DVOLUME_DESC *desc );
	virtual RenderResult LockBox( D3DLOCKED_BOX *locked, const D3DBOX *box, RenderUInt32 flags );
	virtual RenderResult UnlockBox();

	void destroyOwned() { delete this; }

protected:
	virtual ~PosixVolume9() {}

private:
	PosixVolumeTexture9 *m_container;
	PosixImage *m_image;
	PosixResourceInfo m_info;
};

/** A volume texture and its mip chain. */
class PosixVolumeTexture9 : public PosixRefCounted<IDirect3DVolumeTexture9>
{
public:
	static PosixVolumeTexture9 *create( unsigned int width, unsigned int height, unsigned int depth,
		unsigned int levels, RenderUInt32 usage, D3DFORMAT format, D3DPOOL pool );

	virtual RenderUInt32 SetPriority( RenderUInt32 priority );
	virtual RenderUInt32 GetPriority();
	virtual D3DRESOURCETYPE GetType();
	virtual RenderUInt32 SetLOD( RenderUInt32 lod );
	virtual RenderUInt32 GetLOD();
	virtual RenderUInt32 GetLevelCount();
	virtual RenderResult GetLevelDesc( unsigned int level, D3DVOLUME_DESC *desc );
	virtual RenderResult GetVolumeLevel( unsigned int level, IDirect3DVolume9 **volume );
	virtual RenderResult LockBox( unsigned int level, D3DLOCKED_BOX *locked, const D3DBOX *box, RenderUInt32 flags );
	virtual RenderResult UnlockBox( unsigned int level );

	PosixImage &level( unsigned int index ) { return m_levels[index]; }
		PosixResourceLifetime lifetime() const { return m_lifetime; }

protected:
	virtual ~PosixVolumeTexture9();

private:
	PosixVolumeTexture9();

	std::vector<PosixImage> m_levels;
	std::vector<PosixVolume9 *> m_volumes;
		PosixResourceLifetime m_lifetime;
	PosixResourceInfo m_info;
	RenderUInt32 m_lod;
};

//-------------------------------------------------------------------------------------------------

/** A vertex or index buffer's bytes and locks. */
class PosixBufferStorage
{
public:
	PosixBufferStorage() : m_locks( 0 ), m_version( 0 ), m_dirtyBegin( 0 ), m_dirtyEnd( 0 ),
		m_discarded( false ), m_nooverwrite( false ) {}
	bool create( unsigned int length );
	RenderResult lock( unsigned int offset, unsigned int size, void **data, RenderUInt32 flags );
	RenderResult unlock();
	unsigned int length() const { return (unsigned int)m_bytes.size(); }
	const uint8_t *bytes() const { return m_bytes.empty() ? NULL : &m_bytes[0]; }
	uint32_t version() const { return m_version; }
	unsigned int lockCount() const { return m_locks; }
	/// The bytes a writable lock touched since the last upload: a mirror uploads just
	/// [dirtyBegin, dirtyEnd) instead of the whole buffer.  `discarded` says the writer did not
	/// need the old contents (D3DLOCK_DISCARD), which allows orphaning the store.  An empty range
	/// (begin == end) with a moved version means "assume the whole buffer".
	unsigned int dirtyBegin() const { return m_dirtyBegin; }
	unsigned int dirtyEnd() const { return m_dirtyEnd; }
	bool discarded() const { return m_discarded; }
	/// D3DLOCK_NOOVERWRITE: the writer promises the locked range is not read by an in-flight draw.
	/// A mirror may therefore update that range in place even when the buffer has been referenced.
	bool nooverwrite() const { return m_nooverwrite; }
	void clear_dirty() { m_dirtyBegin = m_dirtyEnd = 0; m_discarded = false; m_nooverwrite = false; }

private:
	void mark_dirty( unsigned int offset, unsigned int length );

	std::vector<uint8_t> m_bytes;
	unsigned int m_locks;
	uint32_t m_version;
	unsigned int m_dirtyBegin;
	unsigned int m_dirtyEnd;
	bool m_discarded;
	bool m_nooverwrite;
};

class PosixVertexBuffer9 : public PosixRefCounted<IDirect3DVertexBuffer9>
{
public:
	static PosixVertexBuffer9 *create( unsigned int length, RenderUInt32 usage, RenderUInt32 fvf, D3DPOOL pool );

	virtual RenderUInt32 SetPriority( RenderUInt32 priority );
	virtual RenderUInt32 GetPriority();
	virtual D3DRESOURCETYPE GetType();
	virtual RenderResult Lock( unsigned int offset, unsigned int size, void **data, RenderUInt32 flags );
	virtual RenderResult Unlock();
	virtual RenderResult GetDesc( D3DVERTEXBUFFER_DESC *desc );

	PosixBufferStorage &storage() { return m_storage; }
		PosixResourceLifetime lifetime() const { return m_lifetime; }
	RenderUInt32 usage() const { return m_info.usage; }

protected:
	virtual ~PosixVertexBuffer9();

private:
	PosixVertexBuffer9() : m_lifetime( posixResourceNextLifetime() ), m_fvf( 0 ) {}
	PosixBufferStorage m_storage;
		PosixResourceLifetime m_lifetime;
	PosixResourceInfo m_info;
	RenderUInt32 m_fvf;
};

class PosixIndexBuffer9 : public PosixRefCounted<IDirect3DIndexBuffer9>
{
public:
	/** Only INDEX16 and INDEX32 are index formats. */
	static PosixIndexBuffer9 *create( unsigned int length, RenderUInt32 usage, D3DFORMAT format, D3DPOOL pool );

	virtual RenderUInt32 SetPriority( RenderUInt32 priority );
	virtual RenderUInt32 GetPriority();
	virtual D3DRESOURCETYPE GetType();
	virtual RenderResult Lock( unsigned int offset, unsigned int size, void **data, RenderUInt32 flags );
	virtual RenderResult Unlock();
	virtual RenderResult GetDesc( D3DINDEXBUFFER_DESC *desc );

	PosixBufferStorage &storage() { return m_storage; }
		PosixResourceLifetime lifetime() const { return m_lifetime; }
	RenderUInt32 usage() const { return m_info.usage; }
	D3DFORMAT format() const { return m_format; }

protected:
	virtual ~PosixIndexBuffer9();

private:
	PosixIndexBuffer9() : m_lifetime( posixResourceNextLifetime() ), m_format( D3DFMT_INDEX16 ) {}
	PosixBufferStorage m_storage;
		PosixResourceLifetime m_lifetime;
	PosixResourceInfo m_info;
	D3DFORMAT m_format;
};

#endif // POSIXRESOURCES9_H
