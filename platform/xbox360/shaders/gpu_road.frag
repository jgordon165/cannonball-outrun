#version 450
// GPU renderer: the road's foreground (hwroad's render_foreground), each line as Recorder::road_lines worked it
// out: road 0, road 1, or both with the priority map between them. u[0]: positions a pixel (1, or 0.5 hi-res)
layout(set = 0, binding = 0) uniform sampler2D u_lines;  // R32F 32 x 512
layout(set = 0, binding = 1) uniform sampler2D u_road;   // road pixels, R8 512 x 1024
layout(set = 0, binding = 2) uniform sampler2D u_pmap;   // R8 32 x 32 (rows 0-15, columns 0-7 used)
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

#define LINE(i) texture(u_lines, vec2(((i) + 0.5) * (1.0 / 32.0), (y + 0.5) * (1.0 / 512.0))).r

void main()
{
	float x = floor(v_pix.x + 0.25);
	float y = floor(v_pix.y + 0.25);
	float mode = LINE(2.0);
	float h = floor(x * u[0].x);
	float hp0 = IMOD(LINE(4.0) + h, 4096.0);
	float hp1 = IMOD(LINE(6.0) + h, 4096.0);
	float r0 = BYTE(texture(u_road, vec2((IMOD(hp0, 512.0) + 0.5) * (1.0 / 512.0), (LINE(3.0) + 0.5) * (1.0 / 1024.0))).r);
	float r1 = BYTE(texture(u_road, vec2((IMOD(hp1, 512.0) + 0.5) * (1.0 / 512.0), (LINE(5.0) + 0.5) * (1.0 / 1024.0))).r);
	float p0 = hp0 < 512.0 ? r0 : 3.0;
	float p1 = hp1 < 512.0 ? r1 : 3.0;
	float m = clamp(mode - 1.0, 0.0, 1.0);
	float pm = texture(u_pmap, vec2((p1 + 0.5) * (1.0 / 32.0), (m * 8.0 + p0 + 0.5) * (1.0 / 32.0))).r;
	float one = (mode > 2.5 || (mode > 0.5 && pm > 0.5)) ? 1.0 : 0.0;
	float colour = LINE(one > 0.5 ? 16.0 + p1 : 8.0 + p0);
	if (mode < -0.5)
		discard;
	float ih = floor(colour * (1.0 / 256.0));
	o_color = vec4(UNORM(colour - ih * 256.0), UNORM(ih), 0.0, 0.0);
}
