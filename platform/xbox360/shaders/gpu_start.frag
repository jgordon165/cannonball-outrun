#version 450
// GPU renderer, first pass of a draw: each line's road background colour (hwroad's render_background), else the
// pixel as the last draw left it (a hi-res odd line: its even line's); everything 0 when the screen is off.
// u[0]: on (0 or 1), the screen's width, height
layout(set = 0, binding = 0) uniform sampler2D u_lines;  // R32F 32 x 512 (gpu.hpp, Recorder::road_lines)
layout(set = 0, binding = 1) uniform sampler2D u_prev;   // the index picture, 1024 x 512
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
	float bg = texture(u_lines, vec2(0.5 / 32.0, (y + 0.5) * (1.0 / 512.0))).r;
	float src = texture(u_lines, vec2(1.5 / 32.0, (y + 0.5) * (1.0 / 512.0))).r;
	vec4 prev = texture(u_prev, vec2((x + 0.5) * (1.0 / 1024.0), (src + 0.5) * (1.0 / 512.0)));
	float hi = floor(bg * (1.0 / 256.0));
	vec4 c = vec4(UNORM(BYTE(prev.r)), UNORM(BYTE(prev.g)), UNORM(BYTE(prev.b)), UNORM(BYTE(prev.a)));
	if (bg > -0.5)
		c = vec4(UNORM(bg - hi * 256.0), UNORM(hi), 0.0, 0.0);
	if (u[0].x < 0.5 || x >= u[0].y || y >= u[0].z)
		c = vec4(0.0);
	o_color = c;
}
