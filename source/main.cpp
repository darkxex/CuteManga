#ifdef __SWITCH__
#include <unistd.h>
#include <switch.h>
#include <dirent.h>
#endif
#ifndef __SWITCH__
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <SDL.h>
#include <SDL_image.h>
#include <SDL_ttf.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <dirent.h>

const int SCREEN_WIDTH = 1280;
const int SCREEN_HEIGHT = 720;

enum states { selectmanga, readmanga };
int statenow = selectmanga;

int selectchapter = 0;
int selectpage = 0;
int widthnew = 0;
int heightnew = 0;
int cascademode = 0;
bool helppage = false;
bool existfoldermain = true;
int basexmain = 20;
int baseymain = 20;
bool cascadeactivated = false;

// Settings (saved to sdmc:/CuteManga/settings.cfg)
int zoomStepPercent = 10;   // 5% ~ 50%
int panSpeed = 15;          // 5 ~ 60 px per frame (Sticks)
int touchDragPercent = 100; // 50% ~ 300% (Touch drag distance multiplier)
bool showZoomHud = true;    // Show/hide bottom-right zoom badge & magnifier

bool settingsMenu = false;
int settingsCursor = 0;     // 0: Zoom Step, 1: Stick Move, 2: Touch Drag, 3: Show Zoom HUD

const float MIN_ZOOM = 1.0f; // Never zoom below 100%
const float MAX_ZOOM = 2.0f;
const Uint32 DOUBLE_TAP_MS = 350;
const Uint32 HOLD_THRESHOLD_MS = 180;

std::map<std::string, int> folderBookmarks;

void loadSettings(const std::string& path)
{
	FILE* fp = fopen(path.c_str(), "r");
	if (!fp) return;
	char line[128];
	while (fgets(line, sizeof(line), fp))
	{
		int val = 0;
		if (sscanf(line, "zoom_step=%d", &val) == 1)
		{
			if (val >= 5 && val <= 50) zoomStepPercent = val;
		}
		else if (sscanf(line, "pan_speed=%d", &val) == 1)
		{
			if (val >= 5 && val <= 60) panSpeed = val;
		}
		else if (sscanf(line, "touch_drag=%d", &val) == 1)
		{
			if (val >= 50 && val <= 300) touchDragPercent = val;
		}
		else if (sscanf(line, "show_zoom_hud=%d", &val) == 1)
		{
			showZoomHud = (val != 0);
		}
	}
	fclose(fp);
}

void saveSettings(const std::string& path)
{
	FILE* fp = fopen(path.c_str(), "w");
	if (!fp) return;
	fprintf(fp, "zoom_step=%d\n", zoomStepPercent);
	fprintf(fp, "pan_speed=%d\n", panSpeed);
	fprintf(fp, "touch_drag=%d\n", touchDragPercent);
	fprintf(fp, "show_zoom_hud=%d\n", showZoomHud ? 1 : 0);
	fclose(fp);
}

void loadBookmarks(const std::string& path)
{
	folderBookmarks.clear();
	FILE* fp = fopen(path.c_str(), "r");
	if (!fp) return;
	char line[512];
	while (fgets(line, sizeof(line), fp))
	{
		size_t len = strlen(line);
		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
		{
			line[--len] = '\0';
		}
		char* eq = strrchr(line, '=');
		if (eq && eq != line)
		{
			*eq = '\0';
			int page = atoi(eq + 1);
			if (page >= 0)
			{
				folderBookmarks[std::string(line)] = page;
			}
		}
	}
	fclose(fp);
}

void saveBookmarks(const std::string& path)
{
	FILE* fp = fopen(path.c_str(), "w");
	if (!fp) return;
	for (std::map<std::string, int>::const_iterator it = folderBookmarks.begin(); it != folderBookmarks.end(); ++it)
	{
		fprintf(fp, "%s=%d\n", it->first.c_str(), it->second);
	}
	fclose(fp);
}

class LTexture
{
public:
	LTexture();
	~LTexture();

	bool loadFromFile(const std::string& path);
	bool loadFromRenderedText(TTF_Font* fuente, const std::string& textureText, SDL_Color textColor);
	void free();

	void render(int x, int y, SDL_Rect* clip = NULL);
	void customrenderF(float x, float y, float w, float h, SDL_Rect* clip = NULL);

	int getWidth() const;
	int getHeight() const;

private:
	SDL_Texture* mTexture;
	int mWidth;
	int mHeight;
};

class CachedText
{
public:
	void render(TTF_Font* font, const std::string& text, SDL_Color color, int x, int y)
	{
		if (!font || text.empty()) return;
		if (mFont != font || mText != text ||
			mColor.r != color.r || mColor.g != color.g || mColor.b != color.b || mColor.a != color.a)
		{
			mFont = font;
			mText = text;
			mColor = color;
			mTex.loadFromRenderedText(font, text, color);
		}
		mTex.render(x, y);
	}

	int getWidth(TTF_Font* font, const std::string& text, SDL_Color color)
	{
		if (!font || text.empty()) return 0;
		if (mFont != font || mText != text ||
			mColor.r != color.r || mColor.g != color.g || mColor.b != color.b || mColor.a != color.a)
		{
			mFont = font;
			mText = text;
			mColor = color;
			mTex.loadFromRenderedText(font, text, color);
		}
		return mTex.getWidth();
	}

	void free()
	{
		mTex.free();
		mText.clear();
		mFont = NULL;
	}

private:
	LTexture mTex;
	TTF_Font* mFont = NULL;
	std::string mText;
	SDL_Color mColor = { 0, 0, 0, 0 };
};

SDL_Window* gWindow = NULL;
SDL_Renderer* gRenderer = NULL;

TTF_Font* gFont = NULL;
TTF_Font* gFontcapit = NULL;
TTF_Font* gFont2 = NULL;
TTF_Font* gFont3 = NULL;

LTexture Farest;
LTexture Heart;
LTexture Pagemanga;
LTexture lupa;

CachedText uiLines[16];
CachedText listTextCache[64];

std::vector<LTexture> arraypage;
std::vector<std::string> arraymain;
std::vector<std::string> arraychapter;

LTexture::LTexture() : mTexture(NULL), mWidth(0), mHeight(0) {}

LTexture::~LTexture()
{
	free();
}

bool LTexture::loadFromFile(const std::string& path)
{
	free();
	SDL_Surface* loadedSurface = IMG_Load(path.c_str());
	if (loadedSurface != NULL)
	{
		SDL_SetColorKey(loadedSurface, SDL_TRUE, SDL_MapRGB(loadedSurface->format, 0, 0xFF, 0xFF));
		mTexture = SDL_CreateTextureFromSurface(gRenderer, loadedSurface);
		if (mTexture != NULL)
		{
			mWidth = loadedSurface->w;
			mHeight = loadedSurface->h;
		}
		SDL_FreeSurface(loadedSurface);
	}
	return mTexture != NULL;
}

bool LTexture::loadFromRenderedText(TTF_Font* fuente, const std::string& textureText, SDL_Color textColor)
{
	free();
	if (!fuente) return false;
	SDL_Surface* textSurface = TTF_RenderText_Blended(fuente, textureText.c_str(), textColor);
	if (textSurface != NULL)
	{
		mTexture = SDL_CreateTextureFromSurface(gRenderer, textSurface);
		if (mTexture != NULL)
		{
			mWidth = textSurface->w;
			mHeight = textSurface->h;
		}
		SDL_FreeSurface(textSurface);
	}
	return mTexture != NULL;
}

void LTexture::free()
{
	if (mTexture != NULL)
	{
		SDL_DestroyTexture(mTexture);
		mTexture = NULL;
		mWidth = 0;
		mHeight = 0;
	}
}

void LTexture::render(int x, int y, SDL_Rect* clip)
{
	if (!mTexture) return;
	SDL_Rect renderQuad = { x, y, mWidth, mHeight };
	if (clip != NULL)
	{
		renderQuad.w = clip->w;
		renderQuad.h = clip->h;
	}
	SDL_RenderCopy(gRenderer, mTexture, clip, &renderQuad);
}

void LTexture::customrenderF(float x, float y, float w, float h, SDL_Rect* clip)
{
	if (!mTexture) return;
	SDL_FRect renderQuad = { x, y, w, h };
	SDL_RenderCopyF(gRenderer, mTexture, clip, &renderQuad);
}

int LTexture::getWidth() const { return mWidth; }
int LTexture::getHeight() const { return mHeight; }

void close()
{
	for (int i = 0; i < 16; i++) uiLines[i].free();
	for (int i = 0; i < 64; i++) listTextCache[i].free();

	Farest.free();
	Heart.free();
	Pagemanga.free();
	lupa.free();

	for (size_t x = 0; x < arraypage.size(); x++)
	{
		arraypage[x].free();
	}
	arraypage.clear();

	if (gFont) { TTF_CloseFont(gFont); gFont = NULL; }
	if (gFontcapit) { TTF_CloseFont(gFontcapit); gFontcapit = NULL; }
	if (gFont2) { TTF_CloseFont(gFont2); gFont2 = NULL; }
	if (gFont3) { TTF_CloseFont(gFont3); gFont3 = NULL; }

	if (gRenderer) { SDL_DestroyRenderer(gRenderer); gRenderer = NULL; }
	if (gWindow) { SDL_DestroyWindow(gWindow); gWindow = NULL; }

	TTF_Quit();
	IMG_Quit();
	SDL_Quit();
}

static void clampPanF(float w, float h, float& bx, float& by, bool isCascade, float zoomScale, float totalCascadeH = 0.0f)
{
	if (w > (float)SCREEN_WIDTH)
	{
		float maxX = (w - (float)SCREEN_WIDTH) * 0.5f;
		if (bx > maxX) bx = maxX;
		if (bx < -maxX) bx = -maxX;
	}
	else if (zoomScale > 1.001f)
	{
		float maxX = ((float)SCREEN_WIDTH - w) * 0.5f;
		if (bx > maxX) bx = maxX;
		if (bx < -maxX) bx = -maxX;
	}
	else
	{
		bx = 0.0f;
	}

	if (!isCascade)
	{
		if (h > (float)SCREEN_HEIGHT)
		{
			if (by > 0.0f) by = 0.0f;
			if (by < (float)SCREEN_HEIGHT - h) by = (float)SCREEN_HEIGHT - h;
		}
		else
		{
			by = 0.0f;
		}
	}
	else
	{
		if (by > 0.0f) by = 0.0f;
		if (totalCascadeH > (float)SCREEN_HEIGHT && by < (float)SCREEN_HEIGHT - totalCascadeH)
		{
			by = (float)SCREEN_HEIGHT - totalCascadeH;
		}
	}
}

static bool isSupportedImage(const std::string& name)
{
	const char* exts[] = { ".jpg", ".jpeg", ".png", ".bmp", ".gif", ".webp", ".JPG", ".JPEG", ".PNG", ".WEBP" };
	for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); i++)
	{
		if (name.find(exts[i]) != std::string::npos) return true;
	}
	return false;
}

int main(int argc, char** argv)
{
	(void)argc;
	(void)argv;

#ifdef __SWITCH__
	romfsInit();
#endif

	float targetBaseX = 0.0f;
	float targetBaseY = 0.0f;
	float renderBaseX = 0.0f;
	float renderBaseY = 0.0f;

#ifdef __SWITCH__
	Uint32 sdlFlags = SDL_INIT_VIDEO;
#else
	Uint32 sdlFlags = SDL_INIT_VIDEO | SDL_INIT_JOYSTICK;
#endif

	if (SDL_Init(sdlFlags) >= 0)
	{
		// Best available texture filtering (anisotropic / trilinear) to reduce line shimmer when zooming
		if (!SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "2"))
		{
			SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
		}
#ifdef __SWITCH__
		gWindow = SDL_CreateWindow("sdl2_gles2", 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0);
#else
		gWindow = SDL_CreateWindow("CuteManga", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, SCREEN_WIDTH, SCREEN_HEIGHT, SDL_WINDOW_SHOWN);
#endif
		if (gWindow != NULL)
		{
			gRenderer = SDL_CreateRenderer(gWindow, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
			if (gRenderer != NULL)
			{
				SDL_SetRenderDrawColor(gRenderer, 0xFF, 0xFF, 0xFF, 0xFF);
				IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG | IMG_INIT_WEBP);
				TTF_Init();
			}
		}
	}

#ifdef __SWITCH__
	gFont = TTF_OpenFont("romfs:/lazy.ttf", 16);
	gFont2 = TTF_OpenFont("romfs:/lazy2.ttf", 150);
	gFontcapit = TTF_OpenFont("romfs:/lazy2.ttf", 100);
	gFont3 = TTF_OpenFont("romfs:/lazy2.ttf", 40);

	lupa.loadFromFile("romfs:/lupa.png");
	Heart.loadFromFile("romfs:/heart.png");
	Farest.loadFromFile("romfs:/texture.png");
	std::string foldermain = "sdmc:/CuteManga/";
#else
	gFont = TTF_OpenFont("romfs/lazy.ttf", 16);
	gFont2 = TTF_OpenFont("romfs/lazy2.ttf", 150);
	gFontcapit = TTF_OpenFont("romfs/lazy2.ttf", 100);
	gFont3 = TTF_OpenFont("romfs/lazy2.ttf", 40);
	Heart.loadFromFile("romfs/heart.png");
	Farest.loadFromFile("romfs/texture.png");
	lupa.loadFromFile("romfs/lupa.png");
	std::string foldermain = "./CuteManga/";
#endif

	std::string settingsPath = foldermain + "settings.cfg";
	std::string bookmarksPath = foldermain + "bookmarks.cfg";
	loadSettings(settingsPath);
	loadBookmarks(bookmarksPath);

	arraymain.clear();
	DIR* dirmain;
	struct dirent* entmain;
	if ((dirmain = opendir(foldermain.c_str())) != NULL)
	{
		while ((entmain = readdir(dirmain)) != NULL)
		{
			if (strcmp(entmain->d_name, ".") == 0 || strcmp(entmain->d_name, "..") == 0)
				continue;
			if (entmain->d_type == DT_DIR)
			{
				arraymain.push_back(std::string(entmain->d_name));
			}
		}
		std::sort(arraymain.begin(), arraymain.end());
		closedir(dirmain);
	}
	else
	{
		existfoldermain = false;
	}

	bool cascade = false;
	bool separation = false;
	bool adjust = true;
	float targetZoom = 1.0f;
	float displayZoom = 1.0f;
	SDL_Color textColor = { 50, 50, 50, 255 };

	// Button timers (short tap vs smooth continuous hold)
	Uint32 lastZrTapTime = 0;
	bool zrWasMaxBeforeTap = false;
	Uint32 zrHoldStartTime = 0;
	bool zrContinuousActive = false;

	Uint32 zlHoldStartTime = 0;
	bool zlContinuousActive = false;

	// Touch gesture & inertial glide state
	int touchMode = 0; // 0: none, 1: 1-finger drag, 2: 2-finger pinch/drag, 3: 3-finger swipe
	bool touchCooldown = false;
	u32 activeFingerId = 0;
	float prevTouchX = 0.0f;
	float prevTouchY = 0.0f;
	float smoothPinchDist = 0.0f;
	float smoothPinchMidX = 0.0f;
	float smoothPinchMidY = 0.0f;
	float threeFingerStartX = 0.0f;
	bool threeFingerTriggered = false;
	float velX = 0.0f;
	float velY = 0.0f;

	Uint32 lastFrameTicks = SDL_GetTicks();
	int quit = 0;
	SDL_Event e;

#ifdef __SWITCH__
	padConfigureInput(1, HidNpadStyleSet_NpadStandard);
	PadState pad;
	padInitializeDefault(&pad);
	hidInitializeTouchScreen();
#endif

	auto switchPage = [&](int newPage) {
		if (arraychapter.empty()) return;
		if (newPage < 0) newPage = 0;
		if (newPage >= (int)arraychapter.size()) newPage = (int)arraychapter.size() - 1;
		selectpage = newPage;

		if (!arraymain.empty() && selectchapter >= 0 && selectchapter < (int)arraymain.size())
		{
			folderBookmarks[arraymain[selectchapter]] = selectpage;
			saveBookmarks(bookmarksPath);
		}

		targetZoom = 1.0f;
		displayZoom = 1.0f;
		targetBaseX = 0.0f;
		targetBaseY = 0.0f;
		renderBaseX = 0.0f;
		renderBaseY = 0.0f;
		velX = 0.0f;
		velY = 0.0f;

		if (!cascade)
		{
			Pagemanga.free();
			Pagemanga.loadFromFile(arraychapter[selectpage]);
		}
		else
		{
			float offsetY = 0.0f;
			for (int i = 0; i < selectpage && i < (int)arraypage.size(); i++)
			{
				int tw = arraypage[i].getWidth();
				int th = arraypage[i].getHeight();
				if (tw > 0 && th > 0)
				{
					int baseH = adjust ? ((th * SCREEN_WIDTH) / tw) : ((tw > SCREEN_WIDTH) ? ((th * SCREEN_WIDTH) / tw) : th);
					offsetY += (float)baseH + (separation ? 10.0f : 0.0f);
				}
			}
			targetBaseY = -offsetY;
			renderBaseY = -offsetY;
		}
	};

#ifdef __SWITCH__
	while (appletMainLoop() && !quit)
#else
	while (!quit)
#endif
	{
		Uint32 now = SDL_GetTicks();
		float dt = (now - lastFrameTicks) / 1000.0f;
		if (dt <= 0.0f || dt > 0.05f) dt = 1.0f / 60.0f;
		lastFrameTicks = now;

#ifdef __SWITCH__
		padUpdate(&pad);
		u64 kDown = padGetButtonsDown(&pad);
		u64 kHeld = padGetButtons(&pad);
		u64 kUp = padGetButtonsUp(&pad);

		HidTouchScreenState touchState = { 0 };
		hidGetTouchScreenStates(&touchState, 1);

		// '+' exits cleanly and saves current bookmark
		if (kDown & HidNpadButton_Plus)
		{
			if (statenow == readmanga && !arraymain.empty())
			{
				folderBookmarks[arraymain[selectchapter]] = selectpage;
				saveBookmarks(bookmarksPath);
			}
			quit = 1;
			continue;
		}

		// '-' toggles Settings Menu
		if (kDown & HidNpadButton_Minus)
		{
			settingsMenu = !settingsMenu;
			if (!settingsMenu)
			{
				saveSettings(settingsPath);
			}
		}

		if (settingsMenu)
		{
			bool navUp = (kDown & HidNpadButton_Up) || (kDown & HidNpadButton_StickLUp) || (kDown & HidNpadButton_StickRUp);
			bool navDown = (kDown & HidNpadButton_Down) || (kDown & HidNpadButton_StickLDown) || (kDown & HidNpadButton_StickRDown);
			bool navLeft = (kDown & HidNpadButton_Left) || (kDown & HidNpadButton_StickLLeft) || (kDown & HidNpadButton_StickRLeft);
			bool navRight = (kDown & HidNpadButton_Right) || (kDown & HidNpadButton_StickLRight) || (kDown & HidNpadButton_StickRRight);

			if (navUp) settingsCursor = (settingsCursor + 3) % 4;
			if (navDown) settingsCursor = (settingsCursor + 1) % 4;
			if (navLeft)
			{
				if (settingsCursor == 0)
				{
					zoomStepPercent -= 5;
					if (zoomStepPercent < 5) zoomStepPercent = 5;
				}
				else if (settingsCursor == 1)
				{
					panSpeed -= 5;
					if (panSpeed < 5) panSpeed = 5;
				}
				else if (settingsCursor == 2)
				{
					touchDragPercent -= 25;
					if (touchDragPercent < 50) touchDragPercent = 50;
				}
				else
				{
					showZoomHud = !showZoomHud;
				}
			}
			if (navRight || (kDown & HidNpadButton_A))
			{
				if (settingsCursor == 0 && navRight)
				{
					zoomStepPercent += 5;
					if (zoomStepPercent > 50) zoomStepPercent = 50;
				}
				else if (settingsCursor == 1 && navRight)
				{
					panSpeed += 5;
					if (panSpeed > 60) panSpeed = 60;
				}
				else if (settingsCursor == 2 && navRight)
				{
					touchDragPercent += 25;
					if (touchDragPercent > 300) touchDragPercent = 300;
				}
				else if (settingsCursor == 3)
				{
					showZoomHud = !showZoomHud;
				}
			}
			if (kDown & HidNpadButton_B)
			{
				settingsMenu = false;
				saveSettings(settingsPath);
			}
		}
		else
		{
			if (statenow == readmanga)
			{
				// --- 1. Multi-Touch Gestures (with low-pass anti-jitter & exact Y-origin math) ---
				float dragMultiplier = touchDragPercent / 100.0f;

				if (touchState.count == 0)
				{
					touchMode = 0;
					touchCooldown = false;
					threeFingerTriggered = false;

					if (fabs(velX) > 0.25f || fabs(velY) > 0.25f)
					{
						if (targetZoom > 1.001f || widthnew > SCREEN_WIDTH) targetBaseX += velX;
						if (targetZoom > 1.001f || heightnew > SCREEN_HEIGHT || cascade) targetBaseY += velY;
						float friction = powf(0.90f, dt * 60.0f);
						velX *= friction;
						velY *= friction;
					}
					else
					{
						velX = 0.0f;
						velY = 0.0f;
					}
				}
				else if (touchState.count >= 3)
				{
					float avgX = ((float)touchState.touches[0].x + (float)touchState.touches[1].x + (float)touchState.touches[2].x) / 3.0f;
					if (touchMode != 3)
					{
						touchMode = 3;
						touchCooldown = true;
						threeFingerStartX = avgX;
						threeFingerTriggered = false;
						velX = 0.0f;
						velY = 0.0f;
					}
					else if (!threeFingerTriggered)
					{
						float dx = avgX - threeFingerStartX;
						if (dx <= -90.0f)
						{
							if (selectpage < (int)arraychapter.size() - 1) switchPage(selectpage + 1);
							threeFingerTriggered = true;
						}
						else if (dx >= 90.0f)
						{
							if (selectpage > 0) switchPage(selectpage - 1);
							threeFingerTriggered = true;
						}
					}
				}
				else if (touchState.count == 2 && !touchCooldown)
				{
					float x0 = (float)touchState.touches[0].x;
					float y0 = (float)touchState.touches[0].y;
					float x1 = (float)touchState.touches[1].x;
					float y1 = (float)touchState.touches[1].y;
					float rawDist = hypotf(x1 - x0, y1 - y0);
					float rawMidX = (x0 + x1) * 0.5f;
					float rawMidY = (y0 + y1) * 0.5f;

					if (touchMode != 2)
					{
						touchMode = 2;
						smoothPinchDist = rawDist;
						smoothPinchMidX = rawMidX;
						smoothPinchMidY = rawMidY;
						velX = 0.0f;
						velY = 0.0f;
					}
					else
					{
						// Low-pass filter capacitive sensor noise (eliminates micro-shake)
						float nextDist = smoothPinchDist + (rawDist - smoothPinchDist) * 0.45f;
						float nextMidX = smoothPinchMidX + (rawMidX - smoothPinchMidX) * 0.55f;
						float nextMidY = smoothPinchMidY + (rawMidY - smoothPinchMidY) * 0.55f;

						// Apply pinch only if finger distance moved beyond 1.2px deadzone
						if (smoothPinchDist > 20.0f && fabs(nextDist - smoothPinchDist) > 1.2f)
						{
							float factor = nextDist / smoothPinchDist;
							float oldZoom = targetZoom;
							float newZoom = oldZoom * factor;
							if (newZoom < MIN_ZOOM) newZoom = MIN_ZOOM;
							if (newZoom > MAX_ZOOM) newZoom = MAX_ZOOM;

							if (fabs(newZoom - oldZoom) > 0.0005f)
							{
								float ratio = newZoom / oldZoom;
								// X is centered around SCREEN_WIDTH * 0.5f, while Y is anchored at top (0.0f)
								float px = nextMidX - (float)SCREEN_WIDTH * 0.5f;
								float py = nextMidY;
								targetBaseX = px - (px - targetBaseX) * ratio;
								targetBaseY = py - (py - targetBaseY) * ratio;
								targetZoom = newZoom;
							}
						}

						if (targetZoom > 1.001f || widthnew > SCREEN_WIDTH || heightnew > SCREEN_HEIGHT || cascade)
						{
							float dx = (nextMidX - smoothPinchMidX) * dragMultiplier;
							float dy = (nextMidY - smoothPinchMidY) * dragMultiplier;
							if (fabs(dx) > 0.4f && (targetZoom > 1.001f || widthnew > SCREEN_WIDTH))
							{
								targetBaseX += dx;
							}
							if (fabs(dy) > 0.4f && (targetZoom > 1.001f || heightnew > SCREEN_HEIGHT || cascade))
							{
								targetBaseY += dy;
							}
						}

						smoothPinchDist = nextDist;
						smoothPinchMidX = nextMidX;
						smoothPinchMidY = nextMidY;
					}
				}
				else if (touchState.count == 1 && !touchCooldown)
				{
					if (touchMode == 2)
					{
						// Prevent single-finger jump or random fling when lifting one finger out of a pinch
						touchCooldown = true;
						velX = 0.0f;
						velY = 0.0f;
					}
					else
					{
						float x0 = (float)touchState.touches[0].x;
						float y0 = (float)touchState.touches[0].y;
						u32 fid = touchState.touches[0].finger_id;

						if (touchMode != 1 || activeFingerId != fid)
						{
							touchMode = 1;
							activeFingerId = fid;
							prevTouchX = x0;
							prevTouchY = y0;
							velX = 0.0f;
							velY = 0.0f;
						}
						else
						{
							float dx = (x0 - prevTouchX) * dragMultiplier;
							float dy = (y0 - prevTouchY) * dragMultiplier;
							if (fabs(dx) > 0.3f && (targetZoom > 1.001f || widthnew > SCREEN_WIDTH))
							{
								targetBaseX += dx;
								velX = velX * 0.4f + dx * 0.6f;
							}
							else
							{
								velX *= 0.5f;
							}

							if (fabs(dy) > 0.3f && (targetZoom > 1.001f || heightnew > SCREEN_HEIGHT || cascade))
							{
								targetBaseY += dy;
								velY = velY * 0.4f + dy * 0.6f;
							}
							else
							{
								velY *= 0.5f;
							}

							prevTouchX = x0;
							prevTouchY = y0;
						}
					}
				}

				// --- 2. Analog Sticks (Left Stick & Right Stick move anytime zoomed > 100%) ---
				bool stickUp = (kHeld & HidNpadButton_StickLUp) || (kHeld & HidNpadButton_StickRUp);
				bool stickDown = (kHeld & HidNpadButton_StickLDown) || (kHeld & HidNpadButton_StickRDown);
				bool stickLeft = (kHeld & HidNpadButton_StickLLeft) || (kHeld & HidNpadButton_StickRLeft);
				bool stickRight = (kHeld & HidNpadButton_StickLRight) || (kHeld & HidNpadButton_StickRRight);

				if (stickUp || stickDown || stickLeft || stickRight)
				{
					velX = 0.0f;
					velY = 0.0f;
					float stepMove = (float)panSpeed * (dt * 60.0f);
					if (stickDown && (targetZoom > 1.001f || heightnew > SCREEN_HEIGHT || cascade))
					{
						targetBaseY -= stepMove;
					}
					if (stickUp && (targetZoom > 1.001f || heightnew > SCREEN_HEIGHT || cascade))
					{
						targetBaseY += stepMove;
					}
					if (targetZoom > 1.001f || widthnew > SCREEN_WIDTH)
					{
						if (stickLeft) targetBaseX += stepMove;
						if (stickRight) targetBaseX -= stepMove;
					}
				}

				// --- 3. Screen-centered smooth zoom helper ---
				auto applyCenterZoom = [&](float newZoom) {
					if (newZoom < MIN_ZOOM) newZoom = MIN_ZOOM;
					if (newZoom > MAX_ZOOM) newZoom = MAX_ZOOM;
					float oldZoom = targetZoom;
					if (fabs(newZoom - oldZoom) > 0.0005f)
					{
						float ratio = newZoom / oldZoom;
						float centerY = (float)SCREEN_HEIGHT * 0.5f;
						targetBaseX *= ratio;
						targetBaseY = centerY - (centerY - targetBaseY) * ratio;
						targetZoom = newZoom;
					}
				};

				// --- 4. ZR: Short tap +step%, Hold smooth continuous zoom, Double-Tap Max Zoom ---
				if (kDown & HidNpadButton_ZR)
				{
					zrHoldStartTime = now;
					zrContinuousActive = false;
					if (lastZrTapTime != 0 && (now - lastZrTapTime) <= DOUBLE_TAP_MS)
					{
						if (zrWasMaxBeforeTap)
						{
							targetZoom = 1.0f;
							targetBaseX = 0.0f;
							targetBaseY = 0.0f;
						}
						else
						{
							applyCenterZoom(MAX_ZOOM);
						}
						lastZrTapTime = 0;
					}
					else
					{
						zrWasMaxBeforeTap = (targetZoom >= MAX_ZOOM - 0.001f);
						applyCenterZoom(targetZoom + zoomStepPercent / 100.0f);
						lastZrTapTime = now;
					}
				}
				if ((kHeld & HidNpadButton_ZR) && zrHoldStartTime != 0)
				{
					if ((now - zrHoldStartTime) >= HOLD_THRESHOLD_MS)
					{
						zrContinuousActive = true;
						lastZrTapTime = 0;
						// Smooth constant-velocity zoom proportional to configured step (5x step/sec)
						float zoomPerSec = (zoomStepPercent / 100.0f) * 5.0f;
						applyCenterZoom(targetZoom + zoomPerSec * dt);
					}
				}
				if (kUp & HidNpadButton_ZR)
				{
					zrHoldStartTime = 0;
					zrContinuousActive = false;
				}

				// --- 5. ZL: Short tap -step%, Hold smooth continuous zoom out (Min 100%) ---
				if (kDown & HidNpadButton_ZL)
				{
					zlHoldStartTime = now;
					zlContinuousActive = false;
					applyCenterZoom(targetZoom - zoomStepPercent / 100.0f);
				}
				if ((kHeld & HidNpadButton_ZL) && zlHoldStartTime != 0)
				{
					if ((now - zlHoldStartTime) >= HOLD_THRESHOLD_MS)
					{
						zlContinuousActive = true;
						float zoomPerSec = (zoomStepPercent / 100.0f) * 5.0f;
						applyCenterZoom(targetZoom - zoomPerSec * dt);
					}
				}
				if (kUp & HidNpadButton_ZL)
				{
					zlHoldStartTime = 0;
					zlContinuousActive = false;
				}

				// --- 6. L / R: Previous / Next Page ---
				if (kDown & HidNpadButton_L)
				{
					if (!cascade && selectpage > 0) switchPage(selectpage - 1);
					else { targetZoom = 1.0f; targetBaseX = 0.0f; }
				}
				if (kDown & HidNpadButton_R)
				{
					if (!cascade && selectpage < (int)arraychapter.size() - 1) switchPage(selectpage + 1);
					else { targetZoom = 1.0f; targetBaseX = 0.0f; }
				}
			}
			else if (statenow == selectmanga && !arraymain.empty())
			{
				bool menuDown = (kDown & HidNpadButton_StickLDown) || (kDown & HidNpadButton_StickRDown) || (kDown & HidNpadButton_Down);
				bool menuUp = (kDown & HidNpadButton_StickLUp) || (kDown & HidNpadButton_StickRUp) || (kDown & HidNpadButton_Up);

				if (menuDown)
				{
					if (selectchapter < (int)arraymain.size() - 1)
					{
						selectchapter++;
						baseymain -= 20;
					}
					else
					{
						selectchapter = 0;
						baseymain = 30;
					}
				}
				if (menuUp)
				{
					if (selectchapter > 0)
					{
						selectchapter--;
						baseymain += 20;
					}
					else
					{
						baseymain = 30 - 20 * ((int)arraymain.size() - 1);
						selectchapter = (int)arraymain.size() - 1;
					}
				}
			}

			if (kDown & HidNpadButton_A)
			{
				if (existfoldermain)
				{
					switch (statenow)
					{
					case readmanga:
						if (!cascade) { targetBaseY = 0.0f; renderBaseY = 0.0f; }
						adjust = !adjust;
						break;
					case selectmanga:
						if (!arraymain.empty())
						{
							std::string folderName = arraymain[selectchapter];
							std::string foldertoread = foldermain + folderName + "/";
							arraychapter.clear();
							DIR* dir;
							struct dirent* ent;
							if ((dir = opendir(foldertoread.c_str())) != NULL)
							{
								while ((ent = readdir(dir)) != NULL)
								{
									if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
										continue;
									std::string namefile(ent->d_name);
									if (isSupportedImage(namefile))
									{
										arraychapter.push_back(foldertoread + namefile);
									}
								}
								std::sort(arraychapter.begin(), arraychapter.end());
								closedir(dir);
							}

							if (!arraychapter.empty())
							{
								int savedPage = 0;
								std::map<std::string, int>::iterator it = folderBookmarks.find(folderName);
								if (it != folderBookmarks.end())
								{
									savedPage = it->second;
									if (savedPage < 0) savedPage = 0;
									if (savedPage >= (int)arraychapter.size()) savedPage = (int)arraychapter.size() - 1;
								}

								selectpage = savedPage;
								targetZoom = 1.0f;
								displayZoom = 1.0f;
								targetBaseX = 0.0f;
								targetBaseY = 0.0f;
								renderBaseX = 0.0f;
								renderBaseY = 0.0f;
								velX = 0.0f;
								velY = 0.0f;

								Pagemanga.loadFromFile(arraychapter[selectpage]);
								arraypage.resize(arraychapter.size());
								if (cascadeactivated)
								{
									for (size_t x = 0; x < arraychapter.size(); x++)
									{
										arraypage[x].loadFromFile(arraychapter[x]);
									}
								}
								statenow = readmanga;
								helppage = false;
							}
						}
						break;
					}
				}
			}

			if (kDown & HidNpadButton_X)
			{
				switch (statenow)
				{
				case readmanga:
					if (cascadeactivated)
					{
						cascademode = (cascademode < 2) ? (cascademode + 1) : 0;
						if (cascademode == 1) { separation = false; cascade = true; }
						else if (cascademode == 2) { cascade = true; separation = true; }
						else { cascade = false; separation = false; targetBaseX = 0.0f; targetBaseY = 0.0f; }
					}
					break;
				case selectmanga:
					cascadeactivated = !cascadeactivated;
					break;
				}
			}

			if (kDown & HidNpadButton_StickL)
			{
				helppage = !helppage;
			}

			// Two-stage 'B': 1st press resets zoom to 100%, 2nd press saves bookmark & returns to home
			if (kDown & HidNpadButton_B)
			{
				if (statenow == readmanga)
				{
					if (targetZoom > 1.001f || displayZoom > 1.005f)
					{
						targetZoom = 1.0f;
						targetBaseX = 0.0f;
						targetBaseY = 0.0f;
						velX = 0.0f;
						velY = 0.0f;
					}
					else
					{
						if (!arraymain.empty() && selectchapter >= 0 && selectchapter < (int)arraymain.size())
						{
							folderBookmarks[arraymain[selectchapter]] = selectpage;
							saveBookmarks(bookmarksPath);
						}

						statenow = selectmanga;
						Pagemanga.free();
						for (size_t x = 0; x < arraypage.size(); x++)
						{
							arraypage[x].free();
						}
						arraypage.clear();
						cascade = false;
						separation = false;
						adjust = true;
						targetBaseX = 0.0f;
						targetBaseY = 0.0f;
						renderBaseX = 0.0f;
						renderBaseY = 0.0f;
						targetZoom = 1.0f;
						displayZoom = 1.0f;
						selectpage = 0;
					}
				}
			}
		}
#endif

		while (SDL_PollEvent(&e))
		{
			if (e.type == SDL_QUIT)
			{
				quit = 1;
			}
		}

		// Frame-rate independent exponential smoothing (silky smooth, zero pulsing)
		float zoomLerp = (zrContinuousActive || zlContinuousActive || touchMode == 2)
			? (1.0f - expf(-28.0f * dt))
			: (1.0f - expf(-16.0f * dt));
		float panLerp = (touchMode == 1 || touchMode == 2)
			? (1.0f - expf(-32.0f * dt))
			: (1.0f - expf(-20.0f * dt));

		if (fabs(targetZoom - displayZoom) > 0.0003f)
		{
			displayZoom += (targetZoom - displayZoom) * zoomLerp;
		}
		else
		{
			displayZoom = targetZoom;
		}

		if (fabs(targetBaseX - renderBaseX) > 0.05f)
		{
			renderBaseX += (targetBaseX - renderBaseX) * panLerp;
		}
		else
		{
			renderBaseX = targetBaseX;
		}

		if (fabs(targetBaseY - renderBaseY) > 0.05f)
		{
			renderBaseY += (targetBaseY - renderBaseY) * panLerp;
		}
		else
		{
			renderBaseY = targetBaseY;
		}

		SDL_SetRenderDrawColor(gRenderer, 233, 234, 237, 0xFF);
		SDL_RenderClear(gRenderer);

		switch (statenow)
		{
		case readmanga:
			if (cascade)
			{
				float totalH = 0.0f;
				float maxW = 0.0f;
				for (size_t x = 0; x < arraypage.size(); x++)
				{
					int tw = arraypage[x].getWidth();
					int th = arraypage[x].getHeight();
					if (tw <= 0 || th <= 0) continue;
					float baseW = adjust ? (float)SCREEN_WIDTH : ((tw > SCREEN_WIDTH) ? (float)SCREEN_WIDTH : (float)tw);
					float baseH = adjust ? ((float)th * SCREEN_WIDTH / (float)tw) : ((tw > SCREEN_WIDTH) ? ((float)th * SCREEN_WIDTH / (float)tw) : (float)th);
					float wf = baseW * displayZoom;
					float hf = baseH * displayZoom;
					if (wf > maxW) maxW = wf;
					totalH += hf + (separation ? 10.0f : 0.0f);
				}

				widthnew = (int)round(maxW);
				heightnew = (int)round(totalH);
				clampPanF(maxW, totalH, targetBaseX, targetBaseY, true, displayZoom, totalH);
				clampPanF(maxW, totalH, renderBaseX, renderBaseY, true, displayZoom, totalH);

				float ycascade = 0.0f;
				for (size_t x = 0; x < arraypage.size(); x++)
				{
					int tw = arraypage[x].getWidth();
					int th = arraypage[x].getHeight();
					if (tw <= 0 || th <= 0) continue;

					float baseW = adjust ? (float)SCREEN_WIDTH : ((tw > SCREEN_WIDTH) ? (float)SCREEN_WIDTH : (float)tw);
					float baseH = adjust ? ((float)th * SCREEN_WIDTH / (float)tw) : ((tw > SCREEN_WIDTH) ? ((float)th * SCREEN_WIDTH / (float)tw) : (float)th);

					float wf = baseW * displayZoom;
					float hf = baseH * displayZoom;
					float drawX = ((float)SCREEN_WIDTH - wf) * 0.5f + renderBaseX;
					float drawY = ycascade + renderBaseY;

					if (drawY + hf >= -50.0f && drawY <= (float)SCREEN_HEIGHT + 50.0f)
					{
						arraypage[x].customrenderF(drawX, drawY, wf, hf);
					}
					ycascade += hf + (separation ? 10.0f : 0.0f);
				}
			}
			else
			{
				int tw = Pagemanga.getWidth();
				int th = Pagemanga.getHeight();
				if (tw > 0 && th > 0)
				{
					float baseW = adjust ? (float)SCREEN_WIDTH : ((tw > SCREEN_WIDTH) ? (float)SCREEN_WIDTH : (float)tw);
					float baseH = adjust ? ((float)th * SCREEN_WIDTH / (float)tw) : ((tw > SCREEN_WIDTH) ? ((float)th * SCREEN_WIDTH / (float)tw) : (float)th);

					float wf = baseW * displayZoom;
					float hf = baseH * displayZoom;
					widthnew = (int)round(wf);
					heightnew = (int)round(hf);

					clampPanF(wf, hf, targetBaseX, targetBaseY, false, displayZoom);
					clampPanF(wf, hf, renderBaseX, renderBaseY, false, displayZoom);

					float drawX = ((float)SCREEN_WIDTH - wf) * 0.5f + renderBaseX;
					Pagemanga.customrenderF(drawX, renderBaseY, wf, hf);
				}
			}

			// Optional bottom-right zoom indicator & magnifier icon
			if (showZoomHud && fabs(displayZoom - 1.0f) > 0.005f)
			{
				if (displayZoom >= MAX_ZOOM - 0.01f)
				{
					lupa.render(SCREEN_WIDTH - lupa.getWidth() - 10, SCREEN_HEIGHT - lupa.getHeight() - 42);
				}
				char zoomBuf[32];
				snprintf(zoomBuf, sizeof(zoomBuf), "Zoom: %d%%", (int)round(displayZoom * 100.0f));
				SDL_Rect badgeBg = { SCREEN_WIDTH - 125, SCREEN_HEIGHT - 36, 115, 26 };
				SDL_SetRenderDrawColor(gRenderer, 30, 30, 30, 220);
				SDL_RenderFillRect(gRenderer, &badgeBg);
				uiLines[0].render(gFont, zoomBuf, { 255, 255, 255, 255 }, SCREEN_WIDTH - 115, SCREEN_HEIGHT - 31);
			}

			// L3 Help Overlay
			if (helppage && !settingsMenu)
			{
				SDL_Rect borderRect = { SCREEN_WIDTH / 2 + 28, SCREEN_HEIGHT / 2 + 38, 604, 284 };
				SDL_SetRenderDrawColor(gRenderer, 0, 0, 0, 255);
				SDL_RenderFillRect(gRenderer, &borderRect);

				SDL_Rect bgRect = { SCREEN_WIDTH / 2 + 30, SCREEN_HEIGHT / 2 + 40, 600, 280 };
				SDL_SetRenderDrawColor(gRenderer, 255, 255, 255, 255);
				SDL_RenderFillRect(gRenderer, &bgRect);

				int hx = SCREEN_WIDTH / 2 + 48;
				int hy = SCREEN_HEIGHT / 2 + 54;
				SDL_Color blk = { 0, 0, 0, 255 };

				uiLines[1].render(gFont, "ZR: Tap/Hold Zoom In | Double-Tap: Max Zoom", blk, hx, hy);
				uiLines[2].render(gFont, "ZL: Tap/Hold Zoom Out (Min 100%) | L/R: Page", blk, hx, hy + 28);
				uiLines[3].render(gFont, "L/R-Stick or 1/2-Finger Drag: Pan Anytime", blk, hx, hy + 56);
				uiLines[4].render(gFont, "Pinch: Touch Zoom | 3-Finger Swipe: Prev/Next", blk, hx, hy + 84);
				uiLines[5].render(gFont, "B: Reset 100% (1st) -> Home + Bookmark (2nd)", blk, hx, hy + 112);
				uiLines[6].render(gFont, "A: Fit | X: Cascade | -: Settings | +: Exit", blk, hx, hy + 140);
				uiLines[7].render(gFont, "L3: Show / Hide Help", blk, hx, hy + 168);

				char cfgInfo[128];
				snprintf(cfgInfo, sizeof(cfgInfo), "Page %d/%d | Step:%d%% | Stick:%dpx | Touch:%d%%",
					selectpage + 1, (int)arraychapter.size(), zoomStepPercent, panSpeed, touchDragPercent);
				uiLines[8].render(gFont, cfgInfo, { 80, 80, 80, 255 }, hx, hy + 205);
			}
			break;

		case selectmanga:
			Farest.render(0, 0);

			if (!existfoldermain)
			{
				std::string m1 = "Please create the folder called \"CuteManga\" in";
				std::string m2 = "your SD and put your \"Comic / Manga / Webtoon\" inside";
				std::string m3 = "in a folder with English/Number names.";
				SDL_Color blk = { 0, 0, 0, 255 };
				uiLines[1].render(gFont3, m1, blk, SCREEN_WIDTH / 2 - uiLines[1].getWidth(gFont3, m1, blk) / 2, 100);
				uiLines[2].render(gFont3, m2, blk, SCREEN_WIDTH / 2 - uiLines[2].getWidth(gFont3, m2, blk) / 2, 135);
				uiLines[3].render(gFont3, m3, blk, SCREEN_WIDTH / 2 - uiLines[3].getWidth(gFont3, m3, blk) / 2, 170);
			}

			for (size_t x = 0; x < arraymain.size(); x++)
			{
				int drawY = baseymain + ((int)x * 22);
				if (drawY < -30 || drawY > SCREEN_HEIGHT - 30) continue;

				std::string label = arraymain[x];
				std::map<std::string, int>::iterator bm = folderBookmarks.find(arraymain[x]);
				if (bm != folderBookmarks.end() && bm->second > 0)
				{
					char suffix[32];
					snprintf(suffix, sizeof(suffix), "  [P.%d]", bm->second + 1);
					label += suffix;
				}

				CachedText& itemCache = listTextCache[x % 64];
				if ((int)x == selectchapter)
				{
					Heart.render(basexmain + 12, drawY);
					itemCache.render(gFont, label, { 120, 120, 120, 255 }, basexmain + 30, drawY);
				}
				else
				{
					itemCache.render(gFont, label, { 50, 50, 50, 255 }, basexmain, drawY);
				}
			}

			{
				SDL_Rect bottomBar = { 0, SCREEN_HEIGHT - 35, 1280, 25 };
				SDL_SetRenderDrawColor(gRenderer, 255, 255, 255, 255);
				SDL_RenderFillRect(gRenderer, &bottomBar);
			}

			textColor = { 50, 50, 50, 255 };
			if (!cascadeactivated)
			{
				uiLines[4].render(gFont, "\"A\" Read | \"X\" Enable Cascade | \"-\" Settings | \"+\" Exit", textColor, basexmain, SCREEN_HEIGHT - 30);
			}
			else
			{
				uiLines[4].render(gFont, "\"A\" Read | \"X\" Disable Cascade | \"-\" Settings | \"+\" Exit", textColor, basexmain, SCREEN_HEIGHT - 30);
			}
			break;
		}

		// '-' Settings Menu Overlay
		if (settingsMenu)
		{
			int boxW = 580;
			int boxH = 290;
			int boxX = (SCREEN_WIDTH - boxW) / 2;
			int boxY = (SCREEN_HEIGHT - boxH) / 2;

			SDL_Rect border = { boxX - 3, boxY - 3, boxW + 6, boxH + 6 };
			SDL_SetRenderDrawColor(gRenderer, 0, 0, 0, 255);
			SDL_RenderFillRect(gRenderer, &border);

			SDL_Rect panel = { boxX, boxY, boxW, boxH };
			SDL_SetRenderDrawColor(gRenderer, 250, 250, 252, 255);
			SDL_RenderFillRect(gRenderer, &panel);

			SDL_Color titleCol = { 20, 20, 20, 255 };
			SDL_Color selCol = { 0, 110, 220, 255 };
			SDL_Color normCol = { 60, 60, 60, 255 };

			uiLines[9].render(gFont, "=== Settings (- or B to Save & Close) ===", titleCol, boxX + 30, boxY + 20);

			char opt0[96];
			snprintf(opt0, sizeof(opt0), "%s ZL / ZR Zoom Step:     <  %d%%  >", (settingsCursor == 0) ? ">" : " ", zoomStepPercent);
			uiLines[10].render(gFont, opt0, (settingsCursor == 0) ? selCol : normCol, boxX + 30, boxY + 68);

			char opt1[96];
			snprintf(opt1, sizeof(opt1), "%s Stick Move Distance:    <  %d px  >", (settingsCursor == 1) ? ">" : " ", panSpeed);
			uiLines[11].render(gFont, opt1, (settingsCursor == 1) ? selCol : normCol, boxX + 30, boxY + 106);

			char opt2[96];
			snprintf(opt2, sizeof(opt2), "%s Touch Drag Distance:    <  %d%%  >", (settingsCursor == 2) ? ">" : " ", touchDragPercent);
			uiLines[12].render(gFont, opt2, (settingsCursor == 2) ? selCol : normCol, boxX + 30, boxY + 144);

			char opt3[96];
			snprintf(opt3, sizeof(opt3), "%s Show Zoom HUD & Icon:   <  %s  >", (settingsCursor == 3) ? ">" : " ", showZoomHud ? "ON" : "OFF");
			uiLines[13].render(gFont, opt3, (settingsCursor == 3) ? selCol : normCol, boxX + 30, boxY + 182);

			uiLines[14].render(gFont, "Up/Down: Select | Left/Right: Adjust | - / B: Save", { 100, 100, 100, 255 }, boxX + 30, boxY + 238);
		}

		SDL_RenderPresent(gRenderer);
	}

	close();

#ifdef __SWITCH__
	romfsExit();
#endif

	return 0;
}