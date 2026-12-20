#version 450
// GPU renderer: the picture's colours, each index through the palette (Render::draw_frame): its shadow colour
// with the shadow bit, and in the 2 player mode's split picture, the second view through the second bank.
// u[0]: split (0 or 1), stacked (0 or 1), a view's width, height
layout(set = 0, binding = 0) uniform sampler2D u_a;      // the index picture, or the first view
layout(set = 0, binding = 1) uniform sampler2D u_b;      // the second view
layout(set = 0, binding = 2) uniform sampler2D u_pal;    // A8R8G8B8 128 x 128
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
	bool second = u[0].x > 0.5 && (u[0].y > 0.5 ? y >= u[0].w : x >= u[0].z);
	float sx = second && u[0].y < 0.5 ? x - u[0].z : x;
	float sy = second && u[0].y > 0.5 ? y - u[0].w : y;
	vec2 at = vec2((sx + 0.5) * (1.0 / 1024.0), (sy + 0.5) * (1.0 / 512.0));
	vec4 a = texture(u_a, at);
	vec4 b = texture(u_b, at);
	vec4 c = second ? b : a;
	float i = BYTE(c.r) + 256.0 * BYTE(c.g) + 4096.0 * floor(c.b + 0.5) + (second ? 8192.0 : 0.0);
	vec4 pal = texture(u_pal, AT(i, 128.0, 128.0));
	o_color = vec4(UNORM(BYTE(pal.r)), UNORM(BYTE(pal.g)), UNORM(BYTE(pal.b)), 1.0);
}
