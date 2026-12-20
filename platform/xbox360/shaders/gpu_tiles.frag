#version 450
// GPU renderer: a tile layer's priority 0 tiles (hwtiles::render_tile_layer), 3 bits a pixel, 0 clear.
// u[0]: the x term ((x_clamp - x scroll) & 0x3ff), y scroll & 0x1ff, the pixel scale (1, or 0.5 hi-res);
// u[1]: the 4 page numbers (top left, top right, bottom left, bottom right); u[2]: the tile banks
layout(set = 0, binding = 0) uniform sampler2D u_ram;    // tile RAM, R8 256 x 256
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
	float x = floor(floor(v_pix.x + 0.25) * u[0].z);
	float y = floor(floor(v_pix.y + 0.25) * u[0].z);
	// The tile over this pixel: x = 8 * mx - term (+1024 past the left), y = 8 * my - scroll (+512 past the top)
	float uu = IMOD(x + u[0].x, 1024.0);
	float vv = IMOD(y + u[0].y, 512.0);
	float mx = floor(uu * (1.0 / 8.0));
	float my = floor(vv * (1.0 / 8.0));
	float page = my < 32.0 ? (mx < 64.0 ? u[1].x : u[1].y) : (mx < 64.0 ? u[1].z : u[1].w);
	float index = 4096.0 * page + IMOD(128.0 * my, 4096.0) + IMOD(2.0 * mx, 128.0);
	float hi = BYTE(texture(u_ram, AT(index, 256.0, 256.0)).r);
	float lo = BYTE(texture(u_ram, AT(index + 1.0, 256.0, 256.0)).r);
	float code = IMOD(hi, 32.0) * 256.0 + lo;
	float half_ = floor(code * (1.0 / 4096.0));
	code = IMOD((half_ < 0.5 ? u[2].x : u[2].y) * 4096.0 + code - 4096.0 * half_, 8192.0);
	float colour = IMOD(floor((hi * 256.0 + lo) * (1.0 / 64.0)), 128.0);
	float t = code * 64.0 + (vv - 8.0 * my) * 8.0 + (uu - 8.0 * mx);
	float pix = BYTE(texture(u_tiles, AT(t, 1024.0, 512.0)).r);
	if (hi >= 128.0 || code < 0.5 || pix < 0.5)
		discard;
	float i = colour * 8.0 + pix;
	float ih = floor(i * (1.0 / 256.0));
	o_color = vec4(UNORM(i - ih * 256.0), UNORM(ih), 0.0, 0.0);
}
