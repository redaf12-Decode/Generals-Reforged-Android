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
# The shape of the renderer backend target.
#
# The graphics layer is either an archive linked into libgenerals.so (the historical layout, used on
# every desktop build and by the host tests) or a shared object of its own (libzh_gles.so /
# libzh_vulkan.so).  The split is Android-only on purpose: only the packaged APK needs the renderer
# beside the engine instead of inside it, and the desktop build keeps the single executable the test
# suite links against.
#
# This lives in a module so the rule can be exercised by Tests/test_renderer_backend_library.cmake
# under `cmake -P`, without configuring or building the engine.
function(zh_renderer_backend_library backend separate android out_type out_output_name)
  if(separate AND android)
    set(_type SHARED)
    if(backend STREQUAL "GLES")
      set(_name "zh_gles")
    elseif(backend STREQUAL "VULKAN")
      set(_name "zh_vulkan")
    else()
      message(FATAL_ERROR "zh_renderer_backend_library: unknown backend '${backend}'")
    endif()
  else()
    set(_type STATIC)
    # An empty name means "leave the target's default output name" (posixd3d9 / gles_backend).
    set(_name "")
  endif()
  set(${out_type} "${_type}" PARENT_SCOPE)
  set(${out_output_name} "${_name}" PARENT_SCOPE)
endfunction()
