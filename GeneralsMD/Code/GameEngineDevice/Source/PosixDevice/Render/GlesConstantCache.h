// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The fixed-function constant block memo.
**
** A terrain pass submits many tiles with one transform, one material, one set of lights and one
** viewport.  Build_Constants still rebuilt the whole SdlVertexConstants block for every tile, then
** Upload_Constants compared the bytes and skipped the upload.  The byte comparison saved the GL
** call but not the matrix multiply, inverse-transpose, texture-matrix copies, material packing and
** light packing that made the bytes.
**
** The memo answers one question: since the last build, did any state the builder reads change?
** PosixDevice9 increments ConstantsSerial in every setter that feeds Build_Constants, so a miss is
** the only case that pays for the build.  The serial is deliberately broad - a state the builder
** does not read may still invalidate - because a wrong reuse is a wrong picture and a redundant
** build is only CPU work.
*/

#pragma once

#ifndef GLESCONSTANTCACHE_H
#define GLESCONSTANTCACHE_H

class GlesConstantMemo
{
public:
        GlesConstantMemo() : Serial(~0u), Vertex(false), Pixel(false) {}

        /// True when the vertex half must be rebuilt for this serial.
        bool Needs_Vertex(unsigned serial) const { return serial != Serial || !Vertex; }
        /// True when the pixel half must be rebuilt for this serial.
        bool Needs_Pixel(unsigned serial) const { return serial != Serial || !Pixel; }

        /// Records what the last build actually produced.  A serial change forgets both halves
        /// first: the caller may build only the half its program declares.
        void Built(bool vertex, bool pixel, unsigned serial)
        {
                if (serial != Serial) {
                        Serial = serial;
                        Vertex = false;
                        Pixel = false;
                }
                Vertex = Vertex || vertex;
                Pixel = Pixel || pixel;
        }

        /// A new context, or a reset that rewrote the state behind the setters.
        void Invalidate()
        {
                Serial = ~0u;
                Vertex = false;
                Pixel = false;
        }

        unsigned Built_Serial() const { return Serial; }
        bool Has_Vertex() const { return Vertex; }
        bool Has_Pixel() const { return Pixel; }

private:
        unsigned Serial;
        bool Vertex;
        bool Pixel;
};

#endif // GLESCONSTANTCACHE_H
