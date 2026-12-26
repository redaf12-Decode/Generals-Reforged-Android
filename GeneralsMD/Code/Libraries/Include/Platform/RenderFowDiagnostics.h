// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

#ifndef RENDERFOWDIAGNOSTICS_H
#define RENDERFOWDIAGNOSTICS_H

/*
** The one [GX-FOW] record a session writes.  The shroud's CPU texture can be correct while the
** GPU never draws it, so the record joins both sides: W3DShroud reports the cells and the copy,
** W3DShaderManager reports the binding and the depth rule, and the GLES device reports the
** submitted/refused draw with its program and blend state.  A function-local static in an inline
** function is one object across the static libraries that make up the executable.
*/
struct RenderFowDiagnostics
{
        bool Active;
        unsigned Requested;
        unsigned Submitted;
        unsigned Refused;
        bool SourceLogged;
        bool ShaderLogged;
        bool DrawLogged;
        unsigned SrcWidth;
        unsigned SrcHeight;
        unsigned DstWidth;
        unsigned DstHeight;
        unsigned CellsX;
        unsigned CellsY;
        unsigned SourceUpdates;
        unsigned Copies;
        unsigned UploadsAtDraw;
        unsigned Program;
        unsigned ZFunc;
        unsigned AlphaBlend;
        unsigned SrcBlend;
        unsigned DestBlend;
        bool TextureBound;
        const char *Format;
        const char *Renderer;
        const char *DepthCompare;
};

inline RenderFowDiagnostics &Render_Fow_Diagnostics(void)
{
        static RenderFowDiagnostics state = {};
        return state;
}

#endif // RENDERFOWDIAGNOSTICS_H
