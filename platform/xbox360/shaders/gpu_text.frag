#version 450
// GPU renderer: the text layer's priority 1 tiles (hwtiles::render_text_layer), 3 bits a pixel, 0 clear.
// u[0]: the widescreen offset (config.s16_x_off), tile bank 0, the pixel scale (1, or 0.5 hi-res)
layout(set = 0, binding = 0) uniform sampler2D u_ram;    // text RAM, R8 64 x 64
layout(set = 0, binding = 1) uniform sampler2D u_tiles;  // tile pixels, R8 1024 x 512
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
	float x = floor(floor(v_pix.x + 0.25) * u[0].z) - u[0].x;
	float y = floor(floor(v_pix.y + 0.25) * u[0].z);
	float mx = floor((x + 192.0) * (1.0 / 8.0));
	float my = floor(y * (1.0 / 8.0));
	float index = 2.0 * (my * 64.0 + mx);
	float hi = BYTE(texture(u_ram, AT(index, 64.0, 64.0)).r);
	float lo = BYTE(texture(u_ram, AT(index + 1.0, 64.0, 64.0)).r);
	float colour = IMOD(floor(hi * (1.0 / 2.0)), 8.0);
	float code = IMOD(IMOD(hi, 2.0) * 256.0 + lo + u[0].y * 4096.0, 8192.0);
	float t = code * 64.0 + (y - 8.0 * my) * 8.0 + IMOD(x, 8.0);
	float pix = BYTE(texture(u_tiles, AT(t, 1024.0, 512.0)).r);
	if (x < 0.0 || mx > 63.0 || hi < 128.0 || code < 0.5 || pix < 0.5)
		discard;
	float i = colour * 8.0 + pix;
	float ih = floor(i * (1.0 / 256.0));
	o_color = vec4(UNORM(i - ih * 256.0), UNORM(ih), 0.0, 0.0);
}
