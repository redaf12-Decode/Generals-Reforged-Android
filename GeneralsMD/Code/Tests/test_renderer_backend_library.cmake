#	Copyright 2026 İlyas Akın
#	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
#	This program is free software: you can redistribute it and/or modify
#	it under the terms of the GNU General Public License as published by
#	the Free Software Foundation, either version 3 of the License, or
#	(at your option) any later version.
#
#	This program is distributed in the hope that it will be useful,
#	but WITHOUT ANY WARRANTY; without even the implied warranty of
#	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#	GNU General Public License for more details.
#
#	You should have received a copy of the GNU General Public License
#	along with this program.  If not, see <http://www.gnu.org/licenses/>.
#
# Exercises the renderer-backend library rule under `cmake -P`: no configure, no compiler.
#
#   cmake -P Tests/test_renderer_backend_library.cmake
#
# The split is Android-only.  A desktop build that asked for it must still produce the archive the
# host tests link, or the test suite would need a shared library beside every executable.

include("${CMAKE_CURRENT_LIST_DIR}/../cmake/RendererBackendLibrary.cmake")

set(failures 0)
function(expect backend separate android want_type want_name)
  zh_renderer_backend_library("${backend}" "${separate}" "${android}" got_type got_name)
  if(NOT got_type STREQUAL "${want_type}" OR NOT got_name STREQUAL "${want_name}")
    message(SEND_ERROR
      "FAIL ${backend} separate=${separate} android=${android}: got type='${got_type}' name='${got_name}', "
      "want type='${want_type}' name='${want_name}'")
    set(failures 1 PARENT_SCOPE)
  endif()
endfunction()

# Android + split: the renderer is its own shared object, named for the layer.
expect(GLES   TRUE  TRUE  SHARED zh_gles)
expect(VULKAN TRUE  TRUE  SHARED zh_vulkan)

# No split, or not Android: the historical archive, default output name.
expect(GLES   FALSE TRUE  STATIC "")
expect(VULKAN FALSE TRUE  STATIC "")
expect(GLES   TRUE  FALSE STATIC "")
expect(VULKAN TRUE  FALSE STATIC "")
expect(GLES   FALSE FALSE STATIC "")
expect(VULKAN FALSE FALSE STATIC "")

if(failures)
  message(FATAL_ERROR "renderer backend library rule failed")
endif()
message(STATUS "OK renderer backend library rule")
