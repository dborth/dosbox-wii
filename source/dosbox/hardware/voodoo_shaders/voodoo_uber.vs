#version 450

//  Copyright (C) 2026  Baptiste Mazin (https://github.com/Etsitpab)
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation; either version 2 of the License, or
//  (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License along
//  with this program; if not, write to the Free Software Foundation, Inc.,
//  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.

#extension GL_ARB_separate_shader_objects : require

layout(location = 0) in vec4 a_position;
layout(location = 1) in vec4 a_color;
layout(location = 2) in vec4 a_texcoord0;
layout(location = 3) in vec4 a_texcoord1;
layout(location = 4) in float a_fogblend;
layout(location = 5) in float a_lodblend0;
layout(location = 6) in float a_lodblend1;
layout(location = 7) in vec2  a_guestfb;
layout(location = 8) in float a_lodbase0;
layout(location = 9) in float a_lodbase1;
layout(location = 10) in float a_itw;

layout(location = 0) out vec4 v_color;
layout(location = 1) out vec3 v_gxfb;
layout(location = 2) out vec4 v_texcoord0;
layout(location = 3) out vec4 v_misc1;
layout(location = 4) out vec4 v_texcoord1;
layout(location = 5) out vec3 v_pad;
layout(location = 6) out vec4 v_misc0;

void main()
{
    gl_Position = a_position;
    v_color     = a_color;
    v_texcoord0 = a_texcoord0;
    v_texcoord1 = a_texcoord1;
    v_misc0     = vec4(a_fogblend, a_lodblend0, a_lodblend1, a_itw);
    v_misc1     = vec4(a_lodbase0, a_lodbase1, 0.0, 0.0);
    v_gxfb      = vec3(a_guestfb, a_position.z);
    v_pad       = vec3(0.0);
}
