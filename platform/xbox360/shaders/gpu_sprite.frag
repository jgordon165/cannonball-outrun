#version 450
// GPU renderer: one sprite (hwsprites::render's pixel loop). Each row starts at its word, (addr + pitch *
// rows skipped by the zoom) & 0xffff in its bank, and runs to its end word (u_end); each pixel on screen shows the
// source pixel floor(step * hzoom / 512). 0 and 15 are clear; 10 of a shadow sprite shades what's under it.
// u[0]: top, y step, x, x step; u[1]: addr, pitch, vzoom, hzoom; u[2]: the bank's first pixel, flipped, colour,
// shadow; u[3]: the row ends' first entry; u[4]: the pixels covered, x0, x1, y0, y1
layout(set = 0, binding = 0) uniform sampler2D u_pix;    // sprite pixels, R8 2048 x 1024
layout(set = 0, binding = 1) uniform sampler2D u_end;    // R32F 512 x 1024
layout(location = 0) in vec2 v_pix;
layout(location = 0) out vec4 o_color;
layout(set = 1, binding = 0, std140) uniform Params { vec4 u[6]; };

// Whole numbers in floats, exact below 2^24; every division is by a power of two (xost: a literal's reciprocal)
#define IMOD(a, n) ((a) - (n) * floor((a) * (1.0 / (n))))
// The texel at index i of a texture W x H (powers of two), its centre
#define AT(i, W, H) vec2((IMOD(i, W) + 0.5) * (1.0 / (W)), (floor((i) * (1.0 / (W))) + 0.5) * (1.0 / (H)))
// An 8-bit channel's value
#define BYTE(c) floor((c) * 255.0 + 0.5)
// A value for an 8-bit channel: a quarter over, so it lands on the value rounded or truncated
#define UNORM(k) (((k) + 0.25) * (1.0 / 255.0))

void main()
{
	float x = floor(v_pix.x + 0.25);
	float y = floor(v_pix.y + 0.25);
	float r = (y - u[0].x) * u[0].y;
	float k = (x - u[0].z) * u[0].w;
	float w0 = IMOD(u[1].x + u[1].y * floor(r * u[1].z * (1.0 / 512.0)), 65536.0);
	float ends = texture(u_end, AT(u[3].x + w0, 512.0, 1024.0)).r;
	float p = floor(k * u[1].w * (1.0 / 512.0));
	float wi = floor(p * (1.0 / 8.0));
	float j = p - 8.0 * wi;
	bool flip = u[2].y > 0.5;
	float word = IMOD(flip ? w0 - wi + 65536.0 : w0 + wi, 65536.0);
	float t = u[2].x + word * 8.0 + (flip ? 7.0 - j : j);
	float v = BYTE(texture(u_pix, AT(t, 2048.0, 1024.0)).r);
	if (x < u[4].x || x >= u[4].y || y < u[4].z || y >= u[4].w || wi > ends || v < 0.5 || v > 14.5)
		discard;
	float i = v + u[2].z;
	float ih = floor(i * (1.0 / 256.0));
	vec4 c = vec4(UNORM(i - ih * 256.0), UNORM(ih), 0.0, 0.0);
	if (u[2].w > 0.5 && v > 9.5 && v < 10.5)
		c = vec4(0.0, 0.0, 1.0, 1.0); // blended: red and green kept, the shadow bit set
	o_color = c;
}
