#include <SDL3/SDL.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL_main.h>

#include <emscripten.h>
#include <emscripten/console.h>
#include <emscripten/val.h>

#include <magic_enum/magic_enum.hpp>
#include <magic_enum/magic_enum_switch.hpp>

#include <cstddef>
#include <cstdlib>
#include <cmath>
#include <string>
#include <format>
#include <random>

struct col {
	std::uint8_t r, g, b, a;
};

#define e_col(c) c.r, c.g, c.b, c.a
#define i_col(c) .r = c.r, .g = c.g, .b = c.b, .a = c.a

col rgb(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
	return { r, g, b, 255 };
}

template<typename type>
type as(auto&& in) {
	return static_cast<type>(std::forward<decltype(in)>(in));
}

EM_JS(char*, get_url_parameter_, (const char* parameter), {
	const parameters = window.location.search;
	const search = new URLSearchParams(parameters);
	const result = search.get(UTF8ToString(parameter));
	return stringToNewUTF8(result ? result : "");
});

template<std::size_t extent>
std::string get_url_parameter(const char (&parameter)[extent]) {
	auto result = get_url_parameter_(parameter);
	std::string string(result);
	std::free(result);
	return string;
}

template<typename... format_types>
void log(const std::format_string<format_types...>& format, format_types&&... arguments) {
	emscripten_console_log(std::format(format, std::forward<format_types>(arguments)...).c_str());
}

SDL_Renderer* r{};
float w{}, h{};

std::uint64_t time_frequency{};
std::uint64_t last_time{};
float dt{};

std::random_device rd{};
std::mt19937 mt19{ rd() };
std::uniform_real_distribution<> rng_dist(0.0, 1.0);

float rng() {
	return rng_dist(mt19);
}

float rng(float min, float max) {
	return (rng() * (max - min)) + min;
}

struct pfx {
	float x, y;
	float vx, vy;
	float sz;
	float lifetime, elapsed;
	std::uint8_t r, g, b, a;
};

float pgx{}, pgy{}, pgstr{}; // particle gravity attractor
std::vector<pfx> particles{};

void c_frc(float x, float y, float w, float h, const col& c) {
	SDL_SetRenderDrawColor(r, e_col(c));
	const SDL_FRect rect{ .x = x - (w / 2), .y = y - (h / 2), .w = w, .h = h };
	SDL_RenderFillRect(r, &rect);
}

void c_fsq(float x, float y, float length, const col& c) {
	c_frc(x, y, length, length, c);
}

void iter_pfx() {
	for(auto& p : particles) {
		p.vx += (pgstr * (pgx - p.x)) * dt;
		p.vy += (pgstr * (pgy - p.y)) * dt;

		p.x += p.vx * dt;
		p.y += p.vy * dt;

		p.elapsed += dt;

		col blend{ p.r, p.g, p.b, as<std::uint8_t>(std::lerp(as<float>(p.a), 0.0f, p.elapsed / p.lifetime)) };
		c_fsq(p.x, p.y, p.sz, blend);
	}

	std::erase_if(particles, [](const auto& p) { return p.elapsed >= p.lifetime; });
}

enum class game_type {
	symmetric
};

game_type current = game_type::symmetric;

SDL_Window* window{};

SDL_Texture* targets[3]{};

float px{}, py{}, pvx{}, pvy{};

bool i_lf{}, i_rg{}, i_up{}, i_dn{};
float i_dx{}, i_dy{};

template<auto function, typename... parameter_types>
void gxtile(float x, float y, parameter_types&&... parameters) {
	function(x, y, std::forward<parameter_types>(parameters)...);
	function(w - x, y, std::forward<parameter_types>(parameters)...);
	function(w + x, y, std::forward<parameter_types>(parameters)...);
	function(x, h - y, std::forward<parameter_types>(parameters)...);
	function(x, h + y, std::forward<parameter_types>(parameters)...);
	function(w - x, h + y, std::forward<parameter_types>(parameters)...);
	function(w + x, h + y, std::forward<parameter_types>(parameters)...);
	function(w - x, h - y, std::forward<parameter_types>(parameters)...);
	function(w + x, h - y, std::forward<parameter_types>(parameters)...);
}

template<game_type filter>
requires(filter == game_type::symmetric)
void game() {
#define GPSz 50.0f // player size
#define GPSz2 (GPSz / 2)

#define GPMv 50.0f // acceleration
#define GPMd 0.85f // drag
#define GPMx 20.0f // max velocity
#define GPM2x (GPMx * 2)
#define GPMPt 10.0f // particle threshold
#define GPMPc 0.25f // particle chance

#define GPTC 32 // mirror count
#define GPTD 6 // mirror inset divisor
#define GPTTr 75.0f // mirror top level (min) transparency
#define GPTVOx 6 // mirror velocity offset (max) divisor

	float dvx = -(pvx * GPMd);
	float dvy = -(pvy * GPMd);

	if(i_lf || i_dx < 0) dvx -= GPMv;
	if(i_rg || i_dx > 0) dvx += GPMv;
	if(i_up || i_dy < 0) dvy -= GPMv;
	if(i_dn || i_dy > 0) dvy += GPMv;

	i_dx = 0;
	i_dy = 0;

	pvx += dvx * dt;
	if(std::abs(pvx) > GPMx) pvx = std::copysign(GPMx, pvx);
	pvy += dvy * dt;
	if(std::abs(pvy) > GPMx) pvy = std::copysign(GPMx, pvy);

	if(std::abs(dvx) + std::abs(dvy) > GPMPt && rng() > GPMPc) {
		gxtile<[&](float x, float y) {
			particles.emplace_back(pfx{
				.x = x,
				.y = y,
				.vx = pvx,
				.vy = pvy,
				.sz = rng(2.0f, 3.0f),
				.lifetime = 2,
				.elapsed = 0,
				i_col(rgb(244, 193, 254))
			});
		}>(px, py);
	}

	px += pvx;
	py += pvy;

	if(px < 0) px += w;
	if(px > w) px -= w;
	if(py < 0) py += h;
	if(py > h) py -= h;

	SDL_SetRenderTarget(r, targets[0]);
	SDL_SetRenderDrawColor(r, e_col(rgb(12, 1, 20)));
	SDL_RenderClear(r);

	gxtile<c_fsq>(px, py, GPSz, rgb(234, 206, 255));
	gxtile<c_fsq>(px, py, GPSz2, rgb(12, 1, 20));

	SDL_SetRenderTarget(r, targets[1]);
	SDL_RenderTextureTiled(r, targets[0], nullptr, 0.5, nullptr);

	iter_pfx();

	SDL_SetRenderTarget(r, nullptr);
	SDL_SetRenderDrawColor(r, e_col(rgb(68, 6, 86)));
	SDL_RenderClear(r);
	for(std::size_t i = 0; i < GPTC; ++i) {
		float iw = w / GPTD;
		float ih = h / GPTD;

		const float p = i / as<float>(GPTC);

		SDL_SetTextureAlphaMod(targets[1], as<std::uint8_t>(std::lerp(255.0f, GPTTr, p)));
		const float voxxc = w / GPTVOx;
		const float voxyc = h / GPTVOx;
		const SDL_FRect rect{
			.x = std::lerp(iw + std::lerp(-voxxc, voxxc, (pvx / GPM2x) + 0.5f), 0.0f, p),
			.y = std::lerp(ih + std::lerp(-voxyc, voxyc, (pvy / GPM2x) + 0.5f), 0.0f, p),
			.w = std::lerp(w - (iw * 2), w, p),
			.h = std::lerp(h - (ih * 2), h, p)
		};
		SDL_RenderTexture(r, targets[1], nullptr, &rect);
	}

	pgx = w / 2;
	pgy = h / 2;
	pgstr = 10;
	particles.emplace_back(pfx{
		.x = w / 2,
		.y = (h / 2) + (h / 3),
		.vx = rng(1450.0f, 1550.0f),
		.vy = rng(5.0f, 55.0f),
		.sz = rng(3.0f, 5.0f),
		.lifetime = 5,
		.elapsed = 0,
		i_col(rgb(255, 255, 255))
	});
}

void set_logical_presentation(float x, float y) {
	SDL_SetRenderLogicalPresentation(r, x, y, SDL_LOGICAL_PRESENTATION_STRETCH);

	for(auto& texture : targets) {
		texture = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, x, y);
		SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
	}
}

SDLMAIN_DECLSPEC SDL_AppResult SDLCALL SDL_AppInit(void**, int, char*[]) {
	current = magic_enum::enum_cast<game_type>(get_url_parameter("game")).value_or(current);
	log("got game (or default) '{}'", magic_enum::enum_name(current));

	w = EM_ASM_DOUBLE({ return window.innerWidth; });
	h = EM_ASM_DOUBLE({ return window.innerHeight; });

	SDL_Init(SDL_INIT_VIDEO);
	SDL_SetHint(SDL_HINT_RENDER_VSYNC, "1");
	SDL_CreateWindowAndRenderer(std::string(magic_enum::enum_name(current)).c_str(), w, h, SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &r);
	SDL_SetRenderLogicalPresentation(r, w, h, SDL_LOGICAL_PRESENTATION_STRETCH);

	for(auto& texture : targets) {
		texture = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, w, h);
		SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
	}

	time_frequency = SDL_GetPerformanceFrequency();

	return SDL_APP_CONTINUE;
}

SDLMAIN_DECLSPEC SDL_AppResult SDLCALL SDL_AppIterate(void*) {
	const auto now = SDL_GetPerformanceCounter();
	dt = (now - last_time) / (double) time_frequency;
	last_time = now;

	magic_enum::enum_switch([](auto value) { game<value>(); }, current);

	SDL_RenderPresent(r);
	return SDL_APP_CONTINUE;
}

SDLMAIN_DECLSPEC SDL_AppResult SDLCALL SDL_AppEvent(void*, SDL_Event* event) {
	bool state = false;

	switch(event->type) {
		default: break;

		case SDL_EVENT_WINDOW_RESIZED: {
			set_logical_presentation(as<float>(event->window.data1), as<float>(event->window.data2));
			break;
		}

		case SDL_EVENT_FINGER_MOTION: {
			i_dx = event->tfinger.dx;
			i_dy = event->tfinger.dy;
			break;
		}

		case SDL_EVENT_MOUSE_MOTION: {
			i_dx = event->motion.xrel;
			i_dy = event->motion.yrel;
			break;
		}

		case SDL_EVENT_KEY_DOWN: {
			state = true;
			[[fallthrough]];
		}
		case SDL_EVENT_KEY_UP: {
			switch(event->key.key) {
				default: break;
				case SDLK_A: i_lf = state; break;
				case SDLK_D: i_rg = state; break;
				case SDLK_W: i_up = state; break;
				case SDLK_S: i_dn = state; break;
			}
			break;
		}
	}

	return SDL_APP_CONTINUE;
}

SDLMAIN_DECLSPEC void SDLCALL SDL_AppQuit(void*, SDL_AppResult result) {}
