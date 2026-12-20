#version 450
// GPU renderer: a 2 player view, the index picture at the original resolution (Video::draw_view: hi-res
// pictures halved, every other pixel of every other line). u[0]: the step (1, or 2 hi-res)
layout(set = 0, binding = 0) uniform sampler2D u_index;  // 1024 x 512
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
	float x = floor(v_pix.x + 0.25) * u[0].x;
	float y = floor(v_pix.y + 0.25) * u[0].x;
	vec4 c = texture(u_index, vec2((x + 0.5) * (1.0 / 1024.0), (y + 0.5) * (1.0 / 512.0)));
	o_color = vec4(UNORM(BYTE(c.r)), UNORM(BYTE(c.g)), UNORM(BYTE(c.b)), UNORM(BYTE(c.a)));
}
