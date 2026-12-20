#version 450
// GPU renderer (src/main/gpu/gpu.hpp): a rectangle of the target, given in pixels, a pixel past each side (the
// pixel shaders keep to the rectangle themselves). v_pix: the pixel's own coordinates, its centre whichever
// convention the rasteriser has (a pixel shader takes floor(v_pix + 0.25)).
layout(location = 0) in vec2 a_corner; // 0 or 1, x and y
layout(location = 0) out vec2 v_pix;
// rect: x0, y0, x1, y1 in pixels; place: clip space = place.xy + pixel * place.zw (the backend's, for its y axis)
layout(set = 1, binding = 0, std140) uniform Quad { vec4 rect; vec4 place; } q;

void main()
{
	vec2 p = mix(q.rect.xy - vec2(1.0), q.rect.zw + vec2(1.0), a_corner);
	v_pix = p;
	gl_Position = vec4(q.place.xy + p * q.place.zw, 0.0, 1.0);
}
