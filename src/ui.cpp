#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "ui.h"
#include "engine.h"
#include "rules.h"

#include <graphics.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <random>
#include <string>
#include <vector>

namespace {

const int WIN_W = 1024;
const int WIN_H = 720;

int g_physW = WIN_W;
int g_physH = WIN_H;
IMAGE* g_canvas = nullptr;
HDC g_canvasHdc = nullptr;

int physToLogicalX(int px)
{
    int x = (int)((long long)px * WIN_W / g_physW);
    if (x < 0) x = 0;
    if (x >= WIN_W) x = WIN_W - 1;
    return x;
}

int physToLogicalY(int py)
{
    int y = (int)((long long)py * WIN_H / g_physH);
    if (y < 0) y = 0;
    if (y >= WIN_H) y = WIN_H - 1;
    return y;
}

void applyCanvasMapping()
{
    if (!g_canvas || !g_canvasHdc) return;
    SetMapMode(g_canvasHdc, MM_ANISOTROPIC);
    SetWindowExtEx(g_canvasHdc, WIN_W, WIN_H, nullptr);
    SetViewportExtEx(g_canvasHdc, g_physW, g_physH, nullptr);
    SetViewportOrgEx(g_canvasHdc, 0, 0, nullptr);
}

double querySystemDpiScale()
{
    typedef UINT(WINAPI* GetDpiForSystemFn)();
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        auto getDpi = (GetDpiForSystemFn)GetProcAddress(user32, "GetDpiForSystem");
        if (getDpi) {
            UINT dpi = getDpi();
            if (dpi >= 96) return (double)dpi / 96.0;
        }
    }
    HDC screen = GetDC(nullptr);
    int dpi = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;
    if (screen) ReleaseDC(nullptr, screen);
    if (dpi < 96) dpi = 96;
    return (double)dpi / 96.0;
}

const int BX = 40;
const int BY = 100;
const int CELL = 100;
const int BOARD_SIZE = CELL * rules::N;

const int PANEL_X = 580;
const int PANEL_Y = 88;
const int PANEL_W = 404;
const int PANEL_H = 508;

const int LIST_X = 160;
const int LIST_Y = 152;
const int LIST_W = 704;
const int LIST_ROW_H = 50;
const int LIST_VISIBLE = 8;

const COLORREF COL_BG = RGB(245, 241, 232);
const COLORREF COL_PANEL = RGB(255, 252, 244);
const COLORREF COL_GRID = RGB(196, 178, 148);
const COLORREF COL_GRID_DARK = RGB(154, 132, 100);
const COLORREF COL_RED_CELL = RGB(250, 224, 220);
const COLORREF COL_BLUE_CELL = RGB(220, 236, 250);
const COLORREF COL_GOLD = RGB(230, 180, 60);
const COLORREF COL_RED = RGB(214, 69, 58);
const COLORREF COL_RED_DARK = RGB(152, 42, 34);
const COLORREF COL_BLUE = RGB(47, 111, 181);
const COLORREF COL_BLUE_DARK = RGB(28, 72, 126);
const COLORREF COL_SELECT = RGB(255, 179, 0);
const COLORREF COL_TARGET = RGB(196, 232, 186);
const COLORREF COL_TARGET_HOVER = RGB(96, 160, 100);
const COLORREF COL_TARGET_DOT = RGB(88, 158, 92);
const COLORREF COL_LAST = RGB(255, 243, 196);
const COLORREF COL_TEXT = RGB(60, 52, 45);
const COLORREF COL_SUBTEXT = RGB(122, 109, 95);
const COLORREF COL_BTN = RGB(238, 230, 216);
const COLORREF COL_BTN_HOVER = RGB(226, 214, 194);
const COLORREF COL_BTN_DISABLED = RGB(232, 226, 216);
const COLORREF COL_BTN_BORDER = RGB(196, 178, 148);
const COLORREF COL_BTN_TEXT_DISABLED = RGB(170, 160, 148);
const COLORREF COL_WHITE = RGB(255, 255, 255);
const COLORREF COL_ERR = RGB(190, 50, 40);
const COLORREF COL_OK = RGB(55, 130, 70);
const COLORREF COL_INFO = RGB(158, 96, 30);
const COLORREF COL_ARROW = RGB(120, 108, 96);
const COLORREF COL_CARD = RGB(255, 252, 244);
const COLORREF COL_SHADOW = RGB(222, 214, 200);

uint64_t nowMs()
{
    using namespace std::chrono;
    return (uint64_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

std::wstring widen(const std::string& s)
{
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out((size_t)len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &out[0], len);
    return out;
}

void setUiFont(int size, bool bold = false)
{
    settextstyle(size, 0, L"Microsoft YaHei UI", 0, 0, bold ? FW_BOLD : FW_NORMAL, false, false, false);
}

void fillRoundRect(int l, int t, int r, int b, int rad, COLORREF fill, COLORREF border, int borderW = 1)
{
    setfillcolor(fill);
    setlinecolor(border);
    setlinestyle(PS_SOLID, borderW);
    fillroundrect(l, t, r, b, rad, rad);
}

void drawTextAt(int x, int y, const std::wstring& text, COLORREF color, int size, bool bold = false)
{
    setUiFont(size, bold);
    settextcolor(color);
    outtextxy(x, y, text.c_str());
}

void drawTextCentered(int cx, int cy, const std::wstring& text, COLORREF color, int size, bool bold = false)
{
    setUiFont(size, bold);
    settextcolor(color);
    int w = textwidth(text.c_str());
    int h = textheight(text.c_str());
    outtextxy(cx - w / 2, cy - h / 2 - 1, text.c_str());
}

void drawTextRight(int right, int y, const std::wstring& text, COLORREF color, int size, bool bold = false)
{
    setUiFont(size, bold);
    settextcolor(color);
    int w = textwidth(text.c_str());
    outtextxy(right - w, y, text.c_str());
}

std::vector<std::wstring> wrapText(const std::wstring& text, int maxWidth, int size, bool bold)
{
    setUiFont(size, bold);
    std::vector<std::wstring> lines;
    std::wstring cur;
    for (size_t i = 0; i < text.size(); ++i) {
        wchar_t ch = text[i];
        if (ch == L'\n') {
            lines.push_back(cur);
            cur.clear();
            continue;
        }
        cur.push_back(ch);
        if (cur.size() > 1 && textwidth(cur.c_str()) > maxWidth) {
            wchar_t last = cur.back();
            cur.pop_back();
            lines.push_back(cur);
            cur.clear();
            cur.push_back(last);
        }
    }
    if (!cur.empty() || lines.empty()) lines.push_back(cur);
    return lines;
}

int drawWrapped(int x, int y, int maxWidth, const std::wstring& text, COLORREF color,
    int size, bool bold = false, int lineHeight = 0)
{
    if (lineHeight <= 0) lineHeight = size + 8;
    std::vector<std::wstring> lines = wrapText(text, maxWidth, size, bold);
    setUiFont(size, bold);
    settextcolor(color);
    for (size_t i = 0; i < lines.size(); ++i)
        outtextxy(x, y + (int)i * lineHeight, lines[i].c_str());
    return (int)lines.size() * lineHeight;
}

void drawWrappedCentered(int cx, int y, int maxWidth, const std::wstring& text, COLORREF color,
    int size, bool bold = false, int lineHeight = 0)
{
    if (lineHeight <= 0) lineHeight = size + 8;
    std::vector<std::wstring> lines = wrapText(text, maxWidth, size, bold);
    for (size_t i = 0; i < lines.size(); ++i)
        drawTextCentered(cx, y + (int)i * lineHeight + lineHeight / 2, lines[i], color, size, bold);
}

bool cellInRegion(int r, int c, const int region[6][2])
{
    for (int i = 0; i < 6; ++i)
        if (region[i][0] == r && region[i][1] == c) return true;
    return false;
}

int cellLeft(int col) { return BX + col * CELL; }
int cellTop(int row) { return BY + row * CELL; }
int cellCenterX(int col) { return BX + col * CELL + CELL / 2; }
int cellCenterY(int row) { return BY + row * CELL + CELL / 2; }

bool boardPointToCell(int x, int y, int& row, int& col)
{
    if (x < BX || x >= BX + BOARD_SIZE || y < BY || y >= BY + BOARD_SIZE) return false;
    col = (x - BX) / CELL;
    row = (y - BY) / CELL;
    return true;
}

void paletteCenter(int number, int& cx, int& cy)
{
    int idx = number - 1;
    cx = 652 + (idx % 3) * 132;
    cy = 282 + (idx / 3) * 70;
}

void drawPiece(int row, int col, int piece)
{
    int cx = cellCenterX(col);
    int cy = cellCenterY(row);
    bool red = piece > 0;
    int number = piece > 0 ? piece : -piece;

    setfillcolor(COL_SHADOW);
    solidcircle(cx + 2, cy + 3, 32);
    setfillcolor(red ? COL_RED : COL_BLUE);
    solidcircle(cx, cy, 33);
    setlinecolor(red ? COL_RED_DARK : COL_BLUE_DARK);
    setlinestyle(PS_SOLID, 3);
    circle(cx, cy, 33);
    drawTextCentered(cx, cy - 1, std::to_wstring(number), COL_WHITE, 30, true);
}

void drawArrowBetweenCells(const rules::Move& mv)
{
    double sx = cellCenterX(mv.y0);
    double sy = cellCenterY(mv.x0);
    double ex = cellCenterX(mv.y1);
    double ey = cellCenterY(mv.x1);
    double dx = ex - sx;
    double dy = ey - sy;
    double len = std::sqrt(dx * dx + dy * dy);
    if (len < 1.0) return;
    double ux = dx / len;
    double uy = dy / len;
    double px = -uy;
    double py = ux;

    double startX = sx + ux * 36.0;
    double startY = sy + uy * 36.0;
    double endX = ex - ux * 36.0;
    double endY = ey - uy * 36.0;

    setlinecolor(COL_ARROW);
    setlinestyle(PS_SOLID, 3);
    line((int)std::lround(startX), (int)std::lround(startY),
         (int)std::lround(endX), (int)std::lround(endY));

    POINT pts[3];
    pts[0].x = (int)std::lround(endX);
    pts[0].y = (int)std::lround(endY);
    pts[1].x = (int)std::lround(endX - ux * 14.0 + px * 7.0);
    pts[1].y = (int)std::lround(endY - uy * 14.0 + py * 7.0);
    pts[2].x = (int)std::lround(endX - ux * 14.0 - px * 7.0);
    pts[2].y = (int)std::lround(endY - uy * 14.0 - py * 7.0);
    setfillcolor(COL_ARROW);
    solidpolygon(pts, 3);
}

void drawBoardSurface(const int8_t board[rules::N][rules::N], int selR, int selC,
    const std::vector<rules::Move>* targets, bool hasLast, const rules::Move& last,
    int hoverR, int hoverC)
{
    setfillcolor(COL_SHADOW);
    solidrectangle(BX - 4, BY - 4, BX + BOARD_SIZE + 12, BY + BOARD_SIZE + 12);
    setfillcolor(COL_PANEL);
    solidrectangle(BX - 8, BY - 8, BX + BOARD_SIZE + 8, BY + BOARD_SIZE + 8);
    setlinecolor(COL_GRID);
    setlinestyle(PS_SOLID, 1);
    rectangle(BX - 8, BY - 8, BX + BOARD_SIZE + 8, BY + BOARD_SIZE + 8);

    for (int r = 0; r < rules::N; ++r) {
        for (int c = 0; c < rules::N; ++c) {
            COLORREF tint = COL_PANEL;
            if (cellInRegion(r, c, rules::RED_REGION)) tint = COL_RED_CELL;
            else if (cellInRegion(r, c, rules::BLUE_REGION)) tint = COL_BLUE_CELL;
            setfillcolor(tint);
            solidrectangle(cellLeft(c), cellTop(r), cellLeft(c) + CELL, cellTop(r) + CELL);
        }
    }

    if (hasLast) {
        setfillcolor(COL_LAST);
        solidrectangle(cellLeft(last.y0) + 2, cellTop(last.x0) + 2,
                       cellLeft(last.y0) + CELL - 2, cellTop(last.x0) + CELL - 2);
        solidrectangle(cellLeft(last.y1) + 2, cellTop(last.x1) + 2,
                       cellLeft(last.y1) + CELL - 2, cellTop(last.x1) + CELL - 2);
    }

    if (targets) {
        setfillcolor(COL_TARGET);
        for (const rules::Move& mv : *targets)
            solidrectangle(cellLeft(mv.y1) + 2, cellTop(mv.x1) + 2,
                           cellLeft(mv.y1) + CELL - 2, cellTop(mv.x1) + CELL - 2);
    }

    setlinecolor(COL_GRID);
    setlinestyle(PS_SOLID, 2);
    for (int i = 0; i <= rules::N; ++i) {
        line(BX + i * CELL, BY, BX + i * CELL, BY + BOARD_SIZE);
        line(BX, BY + i * CELL, BX + BOARD_SIZE, BY + i * CELL);
    }
    setlinecolor(COL_GRID_DARK);
    setlinestyle(PS_SOLID, 3);
    rectangle(BX, BY, BX + BOARD_SIZE, BY + BOARD_SIZE);

    // 金色目标角标
    {
        POINT blueCorner[3] = { { BX + 2, BY + 2 }, { BX + 30, BY + 2 }, { BX + 2, BY + 30 } };
        setfillcolor(COL_GOLD);
        solidpolygon(blueCorner, 3);
        int xr = BX + BOARD_SIZE - 1;
        int yr = BY + BOARD_SIZE - 1;
        POINT redCorner[3] = { { xr, yr }, { xr - 30, yr }, { xr, yr - 30 } };
        solidpolygon(redCorner, 3);
    }

    if (targets) {
        for (const rules::Move& mv : *targets) {
            int cx = cellCenterX(mv.y1);
            int cy = cellCenterY(mv.x1);
            bool hovered = (hoverR == mv.x1 && hoverC == mv.y1);
            if (hovered) {
                setlinecolor(COL_TARGET_HOVER);
                setlinestyle(PS_SOLID, 3);
                roundrect(cellLeft(mv.y1) + 4, cellTop(mv.x1) + 4,
                          cellLeft(mv.y1) + CELL - 4, cellTop(mv.x1) + CELL - 4, 10, 10);
            }
            setfillcolor(COL_TARGET_DOT);
            solidcircle(cx, cy, hovered ? 14 : 12);
        }
    }

    for (int r = 0; r < rules::N; ++r)
        for (int c = 0; c < rules::N; ++c)
            if (board[r][c] != 0) drawPiece(r, c, board[r][c]);

    if (hasLast) drawArrowBetweenCells(last);

    if (selR >= 0 && selR < rules::N && selC >= 0 && selC < rules::N) {
        setlinecolor(COL_SELECT);
        setlinestyle(PS_SOLID, 3);
        circle(cellCenterX(selC), cellCenterY(selR), 39);
    }
}

void drawDice(int x, int y, int size, int dice)
{
    fillRoundRect(x, y, x + size, y + size, size / 6, COL_WHITE, COL_GRID_DARK, 2);
    if (dice < 1 || dice > 6) {
        drawTextCentered(x + size / 2, y + size / 2, L"—", COL_SUBTEXT, (int)(size * 0.4), true);
        return;
    }
    int a = (int)(size * 0.27);
    int b = (int)(size * 0.5);
    int c = size - a;
    int xy[6][2];
    int n = 0;
    auto add = [&](int px, int py) { xy[n][0] = px; xy[n][1] = py; ++n; };
    switch (dice) {
    case 1: add(b, b); break;
    case 2: add(a, a); add(c, c); break;
    case 3: add(a, a); add(b, b); add(c, c); break;
    case 4: add(a, a); add(c, a); add(a, c); add(c, c); break;
    case 5: add(a, a); add(c, a); add(b, b); add(a, c); add(c, c); break;
    case 6: add(a, a); add(c, a); add(a, b); add(c, b); add(a, c); add(c, c); break;
    default: break;
    }
    setfillcolor(COL_TEXT);
    int radius = std::max(3, (int)(size * 0.085));
    for (int i = 0; i < n; ++i)
        solidcircle(x + xy[i][0], y + xy[i][1], radius);
}

std::wstring levelNameW(const std::string& level)
{
    if (level == "easy") return L"简单";
    if (level == "medium") return L"普通";
    return L"困难";
}

std::wstring playerLabelW(const GameConfig& cfg, int color)
{
    const PlayerConfig& p = cfg.players[color];
    if (p.type == PlayerType::Human) return cfg.pve ? L"玩家（你）" : L"玩家";
    return std::wstring(L"电脑（") + levelNameW(p.level) + L"）";
}

std::wstring allowedTextW(const GameEngine::Snapshot& snap)
{
    std::wstring out;
    for (size_t i = 0; i < snap.allowedNumbers.size(); ++i) {
        if (i > 0) out += L" / ";
        out += std::to_wstring(snap.allowedNumbers[i]);
    }
    if (out.empty()) out = L"—";
    return out;
}

std::wstring moveSummaryW(const int8_t board[rules::N][rules::N], const rules::Move& mv, int fallbackColor)
{
    int piece = 0;
    if (mv.x1 >= 0 && mv.x1 < rules::N && mv.y1 >= 0 && mv.y1 < rules::N)
        piece = board[mv.x1][mv.y1];
    int color = piece > 0 ? 0 : (piece < 0 ? 1 : fallbackColor);
    std::wstring out;
    if (color == 0) out = L"红方 ";
    else if (color == 1) out = L"蓝方 ";
    int number = piece > 0 ? piece : -piece;
    if (number > 0) out += std::to_wstring(number) + L" 号 ";
    out += L"(" + std::to_wstring(mv.x0) + L"," + std::to_wstring(mv.y0) + L") → (" +
        std::to_wstring(mv.x1) + L"," + std::to_wstring(mv.y1) + L")";
    return out;
}

struct Button {
    int x = 0, y = 0, w = 0, h = 0;
    std::wstring label;
    std::string id;
    bool enabled = true;
    bool primary = false;
    bool selected = false;
};

void drawButton(const Button& b, int mx, int my)
{
    bool hover = b.enabled && mx >= b.x && mx < b.x + b.w && my >= b.y && my < b.y + b.h;
    COLORREF fill, border, textCol;
    int borderW = 1;
    bool bold = false;
    if (!b.enabled) {
        fill = COL_BTN_DISABLED;
        border = RGB(214, 206, 192);
        textCol = COL_BTN_TEXT_DISABLED;
    } else if (b.selected) {
        fill = RGB(255, 238, 204);
        border = COL_GOLD;
        textCol = COL_TEXT;
        borderW = 2;
        bold = true;
    } else if (b.primary) {
        fill = hover ? RGB(228, 84, 72) : COL_RED;
        border = COL_RED_DARK;
        textCol = COL_WHITE;
        borderW = 2;
        bold = true;
    } else {
        fill = hover ? COL_BTN_HOVER : COL_BTN;
        border = COL_BTN_BORDER;
        textCol = COL_TEXT;
    }
    setfillcolor(fill);
    setlinecolor(border);
    setlinestyle(PS_SOLID, borderW);
    fillroundrect(b.x, b.y, b.x + b.w, b.y + b.h, 10, 10);

    int fontSize = 18;
    setUiFont(fontSize, bold);
    while (fontSize > 12 && textwidth(b.label.c_str()) > b.w - 12) {
        --fontSize;
        setUiFont(fontSize, bold);
    }
    settextcolor(textCol);
    int tw = textwidth(b.label.c_str());
    int th = textheight(b.label.c_str());
    outtextxy(b.x + (b.w - tw) / 2, b.y + (b.h - th) / 2 - 1, b.label.c_str());
}

std::string fileNameFromPath(const std::string& path)
{
    size_t pos = path.find_last_of("/\\");
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

std::string uniqueFileIn(const std::string& dir, std::string& err)
{
    err.clear();
    std::vector<GameFileInfo> items = listGameFiles(dir, err);
    err.clear();
    std::string base = makeTimestampFilename();
    std::string stem = base;
    if (stem.size() > 5 && stem.compare(stem.size() - 5, 5, ".json") == 0)
        stem = stem.substr(0, stem.size() - 5);
    auto exists = [&](const std::string& name) {
        for (const GameFileInfo& info : items)
            if (info.fileName == name) return true;
        return false;
    };
    std::string candidate = base;
    int suffix = 2;
    while (exists(candidate)) {
        candidate = stem + "-" + std::to_string(suffix) + ".json";
        ++suffix;
    }
    return dir + "/" + candidate;
}

enum class Screen { Menu, Setup, Layout, Playing, Replay, SaveList, ReplayList, Help };

struct App {
    GameEngine engine;
    GameEngine::Snapshot snap;

    Screen current = Screen::Menu;
    Screen helpReturn = Screen::Menu;
    Screen replayReturn = Screen::Menu;
    bool running = true;
    int mouseX = -1;
    int mouseY = -1;

    std::vector<Button> buttons;
    bool confirmMenu = false;
    bool thinking = false;

    std::wstring message;
    bool messageError = false;

    // 设置页
    bool setupPve = true;
    int setupHumanColor = 0;
    std::string setupLevel = "medium";
    bool setupRandomLayout = false;

    // 布局页
    int layoutColor = -1;
    int layoutSlots[6] = { 0, 0, 0, 0, 0, 0 };
    int paletteSelected = 0;

    // 对局页
    int selectedRow = -1;
    int selectedCol = -1;
    std::vector<rules::Move> legalTargets;

    // 回放页
    ReplayData replayData;
    int replayIndex = 0;
    bool replayPlaying = false;
    int replaySpeed = 1;
    uint64_t replayNextTick = 0;

    // 列表页
    std::vector<GameFileInfo> listItems;
    int listScroll = 0;
    std::wstring listError;

    // 帮助页
    int helpPage = 0;

    void refreshSnapshot() { snap = engine.snapshot(); }
    void info(const std::wstring& text) { message = text; messageError = false; }
    void error(const std::wstring& text) { message = text; messageError = true; }

    void clearBoardSelection()
    {
        selectedRow = -1;
        selectedCol = -1;
        legalTargets.clear();
    }

    void resetLayoutInteraction()
    {
        layoutColor = -1;
        paletteSelected = 0;
        for (int i = 0; i < 6; ++i) layoutSlots[i] = 0;
    }

    void ensureLayoutState();
    bool isLayoutComplete() const;

    void addButton(int x, int y, int w, int h, const std::wstring& label,
        const std::string& id, bool enabled = true, bool primary = false, bool selected = false);
    int hitButton(int x, int y) const;

    void handleMessage(const ExMessage& msg);
    void handleClick(int x, int y);
    void handleKey(unsigned vk);
    void handleEscape();
    void handleWheel(int wheel);
    void handleLayoutClick(int x, int y);
    void handlePlayingClick(int x, int y);
    void handleListClick(int x, int y);
    void onButton(const std::string& id);

    void goMenu();
    void startSetupGame();
    void handleUndo();
    void saveCurrent();
    void exportCurrent();
    void refreshList(Screen screen);
    void clampListScroll();
    void loadSaveItem(const GameFileInfo& info);
    void loadReplayItem(const GameFileInfo& info);
    void startReplay(const ReplayData& data, Screen returnScreen);
    void replaySetIndex(int idx);
    void replayTogglePlay();
    void replayCycleSpeed();
    int replayIntervalMs() const;

    bool runWithThinking(const std::function<bool(std::string&)>& action, std::string& err);

    void update();
    void renderAll();
    void renderToScreen();
    void renderHeader(bool showHelp = true);
    void renderMenu();
    void renderSetup();
    void renderLayout();
    void renderPlaying();
    void renderResultCard(int l, int t, int r, int b);
    void renderReplay();
    void renderLists(Screen screen);
    void renderHelp();
    void drawConfirmCard();
    void drawThinkingOverlay();
    void drawPanelBackground();
    void drawHintBar(const std::wstring& hint, COLORREF color);
};

void App::ensureLayoutState()
{
    if (layoutColor != snap.layoutColor) {
        layoutColor = snap.layoutColor;
        paletteSelected = 0;
        for (int i = 0; i < 6; ++i) layoutSlots[i] = 0;
    }
}

bool App::isLayoutComplete() const
{
    bool used[7] = { false, false, false, false, false, false, false };
    for (int i = 0; i < 6; ++i) {
        int v = layoutSlots[i];
        if (v < 1 || v > 6 || used[v]) return false;
        used[v] = true;
    }
    return true;
}

void App::addButton(int x, int y, int w, int h, const std::wstring& label,
    const std::string& id, bool enabled, bool primary, bool selected)
{
    Button b;
    b.x = x;
    b.y = y;
    b.w = w;
    b.h = h;
    b.label = label;
    b.id = id;
    b.enabled = enabled;
    b.primary = primary;
    b.selected = selected;
    buttons.push_back(b);
}

int App::hitButton(int x, int y) const
{
    for (int i = (int)buttons.size() - 1; i >= 0; --i) {
        const Button& b = buttons[(size_t)i];
        if (!b.enabled) continue;
        if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) return i;
    }
    return -1;
}

void App::goMenu()
{
    current = Screen::Menu;
    confirmMenu = false;
    thinking = false;
    replayPlaying = false;
    clearBoardSelection();
    resetLayoutInteraction();
    message.clear();
    messageError = false;
}

void App::handleMessage(const ExMessage& msg)
{
    if (msg.message == WM_MOUSEMOVE) {
        mouseX = physToLogicalX(msg.x);
        mouseY = physToLogicalY(msg.y);
    } else if (msg.message == WM_LBUTTONDOWN) {
        mouseX = physToLogicalX(msg.x);
        mouseY = physToLogicalY(msg.y);
        handleClick(mouseX, mouseY);
    } else if (msg.message == WM_MOUSEWHEEL) {
        handleWheel(msg.wheel);
    } else if (msg.message == WM_KEYDOWN) {
        handleKey(msg.vkcode);
    }
}

void App::handleClick(int x, int y)
{
    if (thinking) return;
    if (confirmMenu) {
        int idx = hitButton(x, y);
        if (idx >= 0 && (buttons[(size_t)idx].id == "confirm_yes" || buttons[(size_t)idx].id == "confirm_no"))
            onButton(buttons[(size_t)idx].id);
        return;
    }
    int idx = hitButton(x, y);
    if (idx >= 0) {
        onButton(buttons[(size_t)idx].id);
        return;
    }
    if (current == Screen::Layout) {
        handleLayoutClick(x, y);
    } else if (current == Screen::Playing) {
        if (snap.phase == Phase::Moving) handlePlayingClick(x, y);
    } else if (current == Screen::SaveList || current == Screen::ReplayList) {
        handleListClick(x, y);
    }
}

void App::handleKey(unsigned vk)
{
    if (confirmMenu) {
        if (vk == VK_ESCAPE || vk == 'N') {
            confirmMenu = false;
        } else if (vk == VK_RETURN || vk == 'Y') {
            confirmMenu = false;
            goMenu();
        }
        return;
    }
    if (thinking) return;

    if (vk == VK_ESCAPE) {
        handleEscape();
        return;
    }
    if (current == Screen::Playing) {
        if (vk == 'Z' && (GetKeyState(VK_CONTROL) & 0x8000)) handleUndo();
    } else if (current == Screen::Replay) {
        if (vk == VK_SPACE) replayTogglePlay();
        else if (vk == VK_LEFT) { replayPlaying = false; replaySetIndex(replayIndex - 1); }
        else if (vk == VK_RIGHT) { replayPlaying = false; replaySetIndex(replayIndex + 1); }
        else if (vk == VK_HOME) { replayPlaying = false; replaySetIndex(0); }
        else if (vk == VK_END) { replayPlaying = false; replaySetIndex((int)replayData.frames.size() - 1); }
    }
}

void App::handleEscape()
{
    switch (current) {
    case Screen::Menu:
        break;
    case Screen::Setup:
    case Screen::SaveList:
    case Screen::ReplayList:
        goMenu();
        break;
    case Screen::Help:
        current = helpReturn;
        break;
    case Screen::Replay:
        replayPlaying = false;
        current = replayReturn;
        break;
    case Screen::Layout:
        confirmMenu = true;
        message.clear();
        break;
    case Screen::Playing:
        if (snap.phase == Phase::Finished) goMenu();
        else {
            confirmMenu = true;
            message.clear();
        }
        break;
    }
}

void App::handleWheel(int wheel)
{
    if (confirmMenu || thinking) return;
    if (current == Screen::SaveList || current == Screen::ReplayList) {
        int delta = wheel > 0 ? -1 : 1;
        listScroll += delta;
        clampListScroll();
    }
}

bool App::runWithThinking(const std::function<bool(std::string&)>& action, std::string& err)
{
    bool show = engine.config().pve;
    if (show) {
        thinking = true;
        renderToScreen();
    }
    bool ok = action(err);
    thinking = false;
    return ok;
}

void App::handleUndo()
{
    if (snap.phase != Phase::Moving || !snap.canUndo) {
        error(L"当前不能悔棋");
        return;
    }
    std::string err;
    if (engine.undo(err)) {
        clearBoardSelection();
        refreshSnapshot();
        info(L"已悔棋");
    } else {
        error(L"悔棋失败：" + widen(err));
    }
}

void App::saveCurrent()
{
    if (snap.phase != Phase::Moving && snap.phase != Phase::Layout) {
        error(L"当前阶段无法保存");
        return;
    }
    std::string err;
    std::string path = uniqueFileIn(savesDirectory(), err);
    if (!engine.saveToFile(path, err)) {
        error(L"保存失败：" + widen(err));
        return;
    }
    info(L"已保存到 saves/" + widen(fileNameFromPath(path)));
}

void App::exportCurrent()
{
    if (snap.phase != Phase::Moving && snap.phase != Phase::Finished) {
        error(L"当前阶段无法导出对局");
        return;
    }
    std::string err;
    ReplayData tmp;
    if (!engine.buildReplay(tmp, err)) {
        error(L"导出失败：" + widen(err));
        return;
    }
    std::string path = uniqueFileIn(replaysDirectory(), err);
    if (!engine.saveToFile(path, err)) {
        error(L"导出失败：" + widen(err));
        return;
    }
    info(L"已导出回放到 replays/" + widen(fileNameFromPath(path)));
}

void App::startSetupGame()
{
    GameConfig cfg;
    cfg.botSeed = -1;
    cfg.maxMoves = -1;
    cfg.pve = setupPve;
    cfg.players[0] = PlayerConfig{ PlayerType::Human, "hard" };
    cfg.players[1] = PlayerConfig{ PlayerType::Human, "hard" };
    if (setupPve) {
        int botColor = 1 - setupHumanColor;
        cfg.players[setupHumanColor] = PlayerConfig{ PlayerType::Human, "hard" };
        cfg.players[botColor] = PlayerConfig{ PlayerType::Bot, setupLevel };
        cfg.botRandomLayout = setupRandomLayout;
    } else {
        cfg.botRandomLayout = false;
    }
    std::string err;
    if (!engine.startNewGame(cfg, err)) {
        error(L"无法开始对局：" + widen(err));
        return;
    }
    refreshSnapshot();
    clearBoardSelection();
    resetLayoutInteraction();
    confirmMenu = false;
    thinking = false;
    message.clear();
    messageError = false;
    current = (snap.phase == Phase::Layout) ? Screen::Layout : Screen::Playing;
}

void App::refreshList(Screen screen)
{
    std::string err;
    std::string dir = screen == Screen::SaveList ? savesDirectory() : replaysDirectory();
    listItems = listGameFiles(dir, err);
    listScroll = 0;
    listError.clear();
    if (!err.empty()) listError = L"读取目录失败：" + widen(err);
}

void App::clampListScroll()
{
    int maxScroll = std::max(0, (int)listItems.size() - LIST_VISIBLE);
    if (listScroll < 0) listScroll = 0;
    if (listScroll > maxScroll) listScroll = maxScroll;
}

void App::loadSaveItem(const GameFileInfo& item)
{
    std::string path = savesDirectory() + "/" + item.fileName;
    std::string err;
    if (!engine.loadFromFile(path, err)) {
        listError = L"读取存档失败：" + widen(err);
        return;
    }
    refreshSnapshot();
    clearBoardSelection();
    resetLayoutInteraction();
    confirmMenu = false;
    thinking = false;
    message.clear();
    messageError = false;
    if (snap.phase == Phase::Layout) {
        current = Screen::Layout;
    } else {
        current = Screen::Playing;
    }
    info(L"已读取存档：" + widen(item.fileName));
}

void App::loadReplayItem(const GameFileInfo& info)
{
    std::string path = replaysDirectory() + "/" + info.fileName;
    ReplayData data;
    std::string err;
    if (!loadReplayFile(path, data, err)) {
        listError = L"读取回放失败：" + widen(err);
        return;
    }
    startReplay(data, Screen::ReplayList);
}

void App::startReplay(const ReplayData& data, Screen returnScreen)
{
    replayData = data;
    replayIndex = 0;
    replayPlaying = false;
    replaySpeed = 1;
    replayNextTick = 0;
    replayReturn = returnScreen;
    message.clear();
    messageError = false;
    current = Screen::Replay;
}

int App::replayIntervalMs() const
{
    if (replaySpeed <= 0) return 1000;
    if (replaySpeed == 1) return 500;
    return 250;
}

void App::replaySetIndex(int idx)
{
    int last = std::max(0, (int)replayData.frames.size() - 1);
    if (idx < 0) idx = 0;
    if (idx > last) idx = last;
    replayIndex = idx;
    replayNextTick = nowMs() + (uint64_t)replayIntervalMs();
}

void App::replayTogglePlay()
{
    if (replayData.frames.size() <= 1) return;
    if (replayPlaying) {
        replayPlaying = false;
        return;
    }
    if (replayIndex >= (int)replayData.frames.size() - 1) replayIndex = 0;
    replayPlaying = true;
    replayNextTick = nowMs() + (uint64_t)replayIntervalMs();
}

void App::replayCycleSpeed()
{
    replaySpeed = (replaySpeed + 1) % 3;
    if (replayPlaying)
        replayNextTick = nowMs() + (uint64_t)replayIntervalMs();
}

void App::update()
{
    if (current != Screen::Replay || !replayPlaying) return;
    if (replayData.frames.size() <= 1) {
        replayPlaying = false;
        return;
    }
    uint64_t now = nowMs();
    if (now >= replayNextTick) {
        if (replayIndex + 1 < (int)replayData.frames.size()) {
            ++replayIndex;
            replayNextTick = now + (uint64_t)replayIntervalMs();
            if (replayIndex + 1 >= (int)replayData.frames.size()) replayPlaying = false;
        } else {
            replayPlaying = false;
        }
    }
}

void App::handleLayoutClick(int x, int y)
{
    ensureLayoutState();
    int color = snap.layoutColor;
    if (color < 0) return;
    int row = 0, col = 0;
    if (boardPointToCell(x, y, row, col)) {
        const int (*region)[2] = (color == 0 ? rules::RED_REGION : rules::BLUE_REGION);
        int slot = -1;
        for (int i = 0; i < 6; ++i)
            if (region[i][0] == row && region[i][1] == col) { slot = i; break; }
        if (slot < 0) {
            info(L"请点击属于你的 6 个淡色初始格");
            return;
        }
        if (layoutSlots[slot] != 0) {
            int cleared = layoutSlots[slot];
            layoutSlots[slot] = 0;
            info(L"已清除 " + std::to_wstring(cleared) + L" 号棋子");
            return;
        }
        if (paletteSelected == 0) {
            info(L"请先在右侧选择一个数字");
            return;
        }
        int num = paletteSelected;
        layoutSlots[slot] = num;
        paletteSelected = 0;
        if (isLayoutComplete())
            info(L"布局完成，请点击“确认”");
        else
            info(L"已放置 " + std::to_wstring(num) + L" 号棋子");
        return;
    }

    for (int num = 1; num <= 6; ++num) {
        int cx, cy;
        paletteCenter(num, cx, cy);
        int dx = x - cx;
        int dy = y - cy;
        if (dx * dx + dy * dy <= 30 * 30) {
            bool placed = false;
            for (int i = 0; i < 6; ++i)
                if (layoutSlots[i] == num) placed = true;
            if (placed) {
                info(L"该数字已放置，再次点击该棋子可清除");
            } else if (paletteSelected == num) {
                paletteSelected = 0;
                info(L"已取消选择");
            } else {
                paletteSelected = num;
                info(L"已选择 " + std::to_wstring(num) + L" 号，请点击淡色初始格");
            }
            return;
        }
    }
}

void App::handlePlayingClick(int x, int y)
{
    if (snap.phase != Phase::Moving) return;
    if (snap.turnColor < 0 || engine.config().players[snap.turnColor].type != PlayerType::Human) return;

    int row = 0, col = 0;
    if (!boardPointToCell(x, y, row, col)) {
        if (selectedRow >= 0) {
            clearBoardSelection();
            info(L"已取消选择");
        }
        return;
    }

    auto isAllowedPiece = [&](int piece) {
        if (piece == 0) return false;
        int color = piece > 0 ? 0 : 1;
        if (color != snap.turnColor) return false;
        int number = piece > 0 ? piece : -piece;
        for (int n : snap.allowedNumbers)
            if (n == number) return true;
        return false;
    };

    int piece = snap.board[row][col];

    if (selectedRow >= 0) {
        for (const rules::Move& target : legalTargets) {
            if (target.x1 == row && target.y1 == col) {
                rules::Move mv{ selectedRow, selectedCol, row, col };
                int color = snap.turnColor;
                std::string err;
                bool ok = runWithThinking([&](std::string& e) {
                    return engine.submitHumanMove(color, mv, e);
                }, err);
                clearBoardSelection();
                if (!ok) {
                    error(L"走子失败：" + widen(err));
                    return;
                }
                refreshSnapshot();
                message.clear();
                messageError = false;
                return;
            }
        }
        if (isAllowedPiece(piece)) {
            if (row == selectedRow && col == selectedCol) {
                clearBoardSelection();
                info(L"已取消选择");
            } else {
                selectedRow = row;
                selectedCol = col;
                legalTargets = rules::legalMoves(snap.board, snap.turnColor, snap.dice,
                    piece > 0 ? piece : -piece);
                info(L"已选择 " + std::to_wstring(piece > 0 ? piece : -piece) + L" 号棋子");
            }
            return;
        }
        clearBoardSelection();
        if (piece != 0 && ((piece > 0 ? 0 : 1) == snap.turnColor)) {
            error(L"骰子为 " + std::to_wstring(snap.dice) + L"，只能移动 " +
                  allowedTextW(snap) + L" 号棋子");
        } else if (piece != 0) {
            info(L"不能移动对方棋子");
        } else {
            info(L"已取消选择");
        }
        return;
    }

    if (isAllowedPiece(piece)) {
        selectedRow = row;
        selectedCol = col;
        int number = piece > 0 ? piece : -piece;
        legalTargets = rules::legalMoves(snap.board, snap.turnColor, snap.dice, number);
        if (legalTargets.empty())
            info(L"该棋子当前没有可走的目标格");
        else
            info(L"已选择 " + std::to_wstring(number) + L" 号棋子");
    } else if (piece != 0 && ((piece > 0 ? 0 : 1) == snap.turnColor)) {
        error(L"骰子为 " + std::to_wstring(snap.dice) + L"，只能移动 " +
              allowedTextW(snap) + L" 号棋子");
    } else if (piece != 0) {
        info(L"那是对方的棋子，请点击己方可走棋子");
    } else {
        info(L"请点击己方可走的棋子");
    }
}

void App::handleListClick(int x, int y)
{
    if (x < LIST_X || x >= LIST_X + LIST_W) return;
    if (y < LIST_Y || y >= LIST_Y + LIST_ROW_H * LIST_VISIBLE) return;
    int slot = (y - LIST_Y) / LIST_ROW_H;
    int idx = listScroll + slot;
    if (idx < 0 || idx >= (int)listItems.size()) return;
    GameFileInfo picked = listItems[(size_t)idx];
    if (current == Screen::SaveList) loadSaveItem(picked);
    else if (current == Screen::ReplayList) loadReplayItem(picked);
}

void App::onButton(const std::string& id)
{
    if (id == "confirm_yes") {
        confirmMenu = false;
        goMenu();
        return;
    }
    if (id == "confirm_no") {
        confirmMenu = false;
        return;
    }
    if (id == "nav_menu") {
        if (current == Screen::Layout || (current == Screen::Playing && snap.phase != Phase::Finished)) {
            confirmMenu = true;
            message.clear();
        } else {
            goMenu();
        }
        return;
    }
    if (id == "nav_help") {
        if (current != Screen::Help) {
            if (current == Screen::Replay) replayPlaying = false;
            helpReturn = current;
            helpPage = 0;
            current = Screen::Help;
        }
        return;
    }

    if (id == "menu_new") {
        message.clear();
        messageError = false;
        current = Screen::Setup;
        return;
    }
    if (id == "menu_continue") {
        refreshList(Screen::SaveList);
        current = Screen::SaveList;
        return;
    }
    if (id == "menu_replay") {
        refreshList(Screen::ReplayList);
        current = Screen::ReplayList;
        return;
    }
    if (id == "menu_help") {
        helpReturn = Screen::Menu;
        helpPage = 0;
        current = Screen::Help;
        return;
    }
    if (id == "menu_quit") {
        running = false;
        return;
    }

    if (id == "setup_mode_pvp") { setupPve = false; return; }
    if (id == "setup_mode_pve") { setupPve = true; return; }
    if (id == "setup_color_0") { setupHumanColor = 0; return; }
    if (id == "setup_color_1") { setupHumanColor = 1; return; }
    if (id == "setup_level_easy") { setupLevel = "easy"; return; }
    if (id == "setup_level_medium") { setupLevel = "medium"; return; }
    if (id == "setup_level_hard") { setupLevel = "hard"; return; }
    if (id == "setup_random_fixed") { setupRandomLayout = false; return; }
    if (id == "setup_random_random") { setupRandomLayout = true; return; }
    if (id == "setup_start") { startSetupGame(); return; }
    if (id == "setup_back") { goMenu(); return; }

    if (id == "layout_random") {
        ensureLayoutState();
        int perm[6] = { 1, 2, 3, 4, 5, 6 };
        unsigned seed = (unsigned)std::chrono::steady_clock::now().time_since_epoch().count();
        std::mt19937 rng(seed);
        std::shuffle(perm, perm + 6, rng);
        for (int i = 0; i < 6; ++i) layoutSlots[i] = perm[i];
        paletteSelected = 0;
        info(L"已随机生成布局，可点击“确认”");
        return;
    }
    if (id == "layout_clear") {
        ensureLayoutState();
        for (int i = 0; i < 6; ++i) layoutSlots[i] = 0;
        paletteSelected = 0;
        info(L"已清空布局");
        return;
    }
    if (id == "layout_confirm") {
        ensureLayoutState();
        if (!isLayoutComplete()) {
            error(L"请先填满 6 个数字且不重复");
            return;
        }
        int perm[6];
        for (int i = 0; i < 6; ++i) perm[i] = layoutSlots[i];
        int code = rules::encodeLayout(perm);
        if (code < 0) {
            error(L"布局非法");
            return;
        }
        int color = snap.layoutColor;
        std::string err;
        bool ok = runWithThinking([&](std::string& e) {
            return engine.submitHumanLayoutCode(color, code, e);
        }, err);
        if (!ok) {
            error(L"布局提交失败：" + widen(err));
            return;
        }
        refreshSnapshot();
        clearBoardSelection();
        resetLayoutInteraction();
        message.clear();
        messageError = false;
        if (snap.phase == Phase::Layout) {
            info(L"布局已确认");
        } else {
            current = Screen::Playing;
        }
        return;
    }
    if (id == "layout_save") { saveCurrent(); return; }

    if (id == "play_undo") { handleUndo(); return; }
    if (id == "play_save") { saveCurrent(); return; }
    if (id == "play_export") { exportCurrent(); return; }

    if (id == "result_again") {
        GameConfig cfg = engine.config();
        cfg.botSeed = -1;
        cfg.maxMoves = -1;
        std::string err;
        if (!engine.startNewGame(cfg, err)) {
            error(L"无法开始新对局：" + widen(err));
            return;
        }
        refreshSnapshot();
        clearBoardSelection();
        resetLayoutInteraction();
        confirmMenu = false;
        thinking = false;
        message.clear();
        messageError = false;
        current = (snap.phase == Phase::Layout) ? Screen::Layout : Screen::Playing;
        return;
    }
    if (id == "result_export") { exportCurrent(); return; }
    if (id == "result_replay") {
        ReplayData data;
        std::string err;
        if (!engine.buildReplay(data, err)) {
            error(L"无法进入回放：" + widen(err));
            return;
        }
        startReplay(data, Screen::Playing);
        return;
    }
    if (id == "result_menu") { goMenu(); return; }

    if (id == "replay_first") { replayPlaying = false; replaySetIndex(0); return; }
    if (id == "replay_prev") { replayPlaying = false; replaySetIndex(replayIndex - 1); return; }
    if (id == "replay_toggle") { replayTogglePlay(); return; }
    if (id == "replay_next") { replayPlaying = false; replaySetIndex(replayIndex + 1); return; }
    if (id == "replay_last") { replayPlaying = false; replaySetIndex((int)replayData.frames.size() - 1); return; }
    if (id == "replay_speed") { replayCycleSpeed(); return; }
    if (id == "replay_back") {
        replayPlaying = false;
        current = replayReturn;
        return;
    }

    if (id == "list_refresh") {
        refreshList(current);
        return;
    }
    if (id == "list_prev") {
        listScroll -= LIST_VISIBLE;
        clampListScroll();
        return;
    }
    if (id == "list_next") {
        listScroll += LIST_VISIBLE;
        clampListScroll();
        return;
    }
    if (id == "list_back") { goMenu(); return; }

    if (id == "help_prev") {
        if (helpPage > 0) --helpPage;
        return;
    }
    if (id == "help_next") {
        if (helpPage < 2) ++helpPage;
        return;
    }
    if (id == "help_back") {
        current = helpReturn;
        return;
    }
}

void App::drawPanelBackground()
{
    fillRoundRect(PANEL_X, PANEL_Y, PANEL_X + PANEL_W, PANEL_Y + PANEL_H, 16, COL_PANEL, COL_GRID, 2);
}

void App::drawHintBar(const std::wstring& hint, COLORREF color)
{
    fillRoundRect(40, 614, 540, 696, 12, COL_PANEL, COL_GRID, 1);
    drawWrapped(56, 628, 468, hint, color, 15, false, 21);
}

void App::drawThinkingOverlay()
{
    int l = BX + (BOARD_SIZE - 300) / 2;
    int t = BY + (BOARD_SIZE - 100) / 2;
    int r = l + 300;
    int b = t + 100;
    setfillcolor(COL_SHADOW);
    solidroundrect(l + 5, t + 5, r + 5, b + 5, 16, 16);
    fillRoundRect(l, t, r, b, 16, COL_CARD, COL_GOLD, 3);
    drawTextCentered(l + 150, t + 36, L"电脑思考中…", COL_TEXT, 24, true);
    drawTextCentered(l + 150, t + 72, L"正在搜索最佳着法", COL_SUBTEXT, 14, false);
}

void App::drawConfirmCard()
{
    setfillcolor(COL_SHADOW);
    solidroundrect(257, 216, 777, 476, 18, 18);
    fillRoundRect(252, 210, 772, 470, 18, COL_CARD, COL_GOLD, 3);
    drawTextCentered(512, 252, L"返回主菜单？", COL_TEXT, 26, true);
    drawWrappedCentered(512, 302, 420,
        L"当前对局尚未结束，未保存的进度将会丢失。\n确定要返回主菜单吗？",
        COL_SUBTEXT, 17, false, 30);
}

void App::renderHeader(bool showHelp)
{
    setlinecolor(COL_GRID);
    setlinestyle(PS_SOLID, 1);
    line(24, 64, WIN_W - 24, 64);
    drawTextAt(32, 14, L"爱因斯坦棋 · EinStein würfelt nicht!", COL_TEXT, 26, true);
    int right = WIN_W - 24;
    if (showHelp) {
        addButton(right - 78, 14, 78, 36, L"帮助", "nav_help");
        right -= 78 + 8;
    }
    addButton(right - 88, 14, 88, 36, L"主菜单", "nav_menu");
}

void App::renderMenu()
{
    drawTextCentered(512, 126, L"爱因斯坦棋", COL_TEXT, 56, true);
    drawTextCentered(512, 186, L"EinStein würfelt nicht!", COL_GOLD, 24, true);
    drawTextCentered(512, 224, L"", COL_SUBTEXT, 16, false);

    drawDice(432, 252, 44, 3);
    drawDice(490, 252, 44, 5);
    drawDice(548, 252, 44, 1);

    int bw = 280;
    int bh = 54;
    int bx = (WIN_W - bw) / 2;
    int y = 326;
    int gap = 14;
    const wchar_t* labels[5] = { L"开始新对局", L"继续游戏", L"对局回放", L"游戏帮助", L"退出游戏" };
    const char* ids[5] = { "menu_new", "menu_continue", "menu_replay", "menu_help", "menu_quit" };
    for (int i = 0; i < 5; ++i)
        addButton(bx, y + i * (bh + gap), bw, bh, labels[i], ids[i], true, i == 0);

    drawTextCentered(512, 684, L"", COL_SUBTEXT, 14, false);
}

void App::renderSetup()
{
    renderHeader();
    setfillcolor(COL_SHADOW);
    solidroundrect(227, 98, 807, 666, 18, 18);
    fillRoundRect(222, 92, 802, 660, 18, COL_PANEL, COL_GRID, 2);
    drawTextAt(260, 112, L"对局设置", COL_TEXT, 28, true);

    drawTextAt(260, 174, L"对局模式", COL_TEXT, 18, true);
    addButton(380, 164, 170, 46, L"玩家对战", "setup_mode_pvp", true, false, !setupPve);
    addButton(562, 164, 170, 46, L"人机对战", "setup_mode_pve", true, false, setupPve);

    if (setupPve) {
        drawTextAt(260, 238, L"我方颜色", COL_TEXT, 18, true);
        addButton(380, 228, 170, 46, L"红方", "setup_color_0", true, false, setupHumanColor == 0);
        addButton(562, 228, 170, 46, L"蓝方", "setup_color_1", true, false, setupHumanColor == 1);

        drawTextAt(260, 302, L"电脑难度", COL_TEXT, 18, true);
        addButton(380, 292, 112, 46, L"简单", "setup_level_easy", true, false, setupLevel == "easy");
        addButton(500, 292, 112, 46, L"普通", "setup_level_medium", true, false, setupLevel == "medium");
        addButton(620, 292, 112, 46, L"困难", "setup_level_hard", true, false, setupLevel == "hard");

        drawTextAt(260, 366, L"电脑布局", COL_TEXT, 18, true);
        addButton(380, 356, 170, 46, L"固定布局", "setup_random_fixed", true, false, !setupRandomLayout);
        addButton(562, 356, 170, 46, L"随机布局", "setup_random_random", true, false, setupRandomLayout);

        std::wstring botLabel = std::wstring(L"电脑（") + levelNameW(setupLevel) + L"）";
        drawTextAt(380, 428, L"红方：" + std::wstring(setupHumanColor == 0 ? L"玩家（你）" : botLabel.c_str()),
            COL_RED_DARK, 18, true);
        drawTextAt(380, 458, L"蓝方：" + std::wstring(setupHumanColor == 1 ? L"玩家（你）" : botLabel.c_str()),
            COL_BLUE_DARK, 18, true);
        drawTextAt(380, 498, setupRandomLayout
            ? L""
            : L"", COL_SUBTEXT, 15, false);
    } else {
        drawTextAt(260, 240, L"模式说明", COL_TEXT, 18, true);
        drawWrapped(380, 240, 390,
            L"玩家对战：红蓝双方都由本机玩家操作。\n先依次完成双方布局（红方 → 蓝方），然后轮流掷骰走子；轮到谁就由谁点击操作。",
            COL_TEXT, 17, false, 30);
        drawTextAt(380, 420, L"红方：玩家", COL_RED_DARK, 18, true);
        drawTextAt(380, 450, L"蓝方：玩家", COL_BLUE_DARK, 18, true);
        drawTextAt(380, 498, L"", COL_SUBTEXT, 15, false);
    }

    setlinecolor(COL_GRID);
    setlinestyle(PS_SOLID, 1);
    line(260, 548, 764, 548);
    addButton(380, 574, 176, 48, L"开始对局", "setup_start", true, true);
    addButton(572, 574, 176, 48, L"返回", "setup_back");
    drawTextCentered(512, 684, L"Esc 返回主菜单", COL_SUBTEXT, 14, false);
}

void App::renderLayout()
{
    refreshSnapshot();
    renderHeader();
    ensureLayoutState();
    int color = snap.layoutColor;
    if (color < 0) {
        drawTextCentered(512, 360, L"当前不在布局阶段", COL_SUBTEXT, 20, true);
        return;
    }
    const int (*region)[2] = (color == 0 ? rules::RED_REGION : rules::BLUE_REGION);

    int8_t layoutBoard[rules::N][rules::N];
    for (int r = 0; r < rules::N; ++r)
        for (int c = 0; c < rules::N; ++c) layoutBoard[r][c] = 0;
    int sign = color == 0 ? 1 : -1;
    for (int i = 0; i < 6; ++i) {
        if (layoutSlots[i] != 0)
            layoutBoard[region[i][0]][region[i][1]] = (int8_t)(sign * layoutSlots[i]);
    }

    int hoverR = -1, hoverC = -1;
    boardPointToCell(mouseX, mouseY, hoverR, hoverC);
    drawBoardSurface(layoutBoard, -1, -1, nullptr, false, rules::Move{}, -1, -1);

    for (int i = 0; i < 6; ++i) {
        int r = region[i][0];
        int c = region[i][1];
        int l = cellLeft(c);
        int t = cellTop(r);
        if (layoutSlots[i] == 0) {
            int cx = cellCenterX(c);
            int cy = cellCenterY(r);
            setlinecolor(COL_GRID);
            setlinestyle(PS_SOLID, 2);
            line(cx - 12, cy, cx + 12, cy);
            line(cx, cy - 12, cx, cy + 12);
        }
        if (hoverR == r && hoverC == c) {
            setlinecolor(COL_SELECT);
            setlinestyle(PS_SOLID, 3);
            rectangle(l + 4, t + 4, l + CELL - 4, t + CELL - 4);
        }
    }

    drawPanelBackground();
    int px = PANEL_X + 20;
    int right = PANEL_X + PANEL_W - 20;
    COLORREF sideColor = color == 0 ? COL_RED_DARK : COL_BLUE_DARK;
    drawTextAt(px, 104, L"布局阶段", COL_TEXT, 24, true);
    std::wstring sideText = (color == 0 ? L"红方布局" : L"蓝方布局");
    if (engine.config().pve) sideText += L" · 玩家（你）";
    else sideText += L" · 玩家";
    drawTextAt(px, 142, sideText, sideColor, 22, true);
    drawTextAt(px, 178, L"请把 1~6 号棋子放置到淡色初始格", COL_SUBTEXT, 15, false);

    setlinecolor(COL_GRID);
    setlinestyle(PS_SOLID, 1);
    line(px, 206, right, 206);
    drawTextAt(px, 220, L"待放置棋子", COL_TEXT, 16, true);

    bool complete = isLayoutComplete();
    int placedCount = 0;
    for (int i = 0; i < 6; ++i)
        if (layoutSlots[i] != 0) ++placedCount;
    for (int num = 1; num <= 6; ++num) {
        int cx, cy;
        paletteCenter(num, cx, cy);
        bool placed = false;
        for (int i = 0; i < 6; ++i)
            if (layoutSlots[i] == num) placed = true;
        bool selected = (paletteSelected == num);
        int dx = mouseX - cx;
        int dy = mouseY - cy;
        bool hover = (dx * dx + dy * dy <= 30 * 30);
        COLORREF fill;
        COLORREF border;
        int borderW = 2;
        COLORREF textCol = COL_TEXT;
        if (placed) {
            fill = RGB(236, 231, 223);
            border = RGB(204, 196, 184);
            textCol = COL_BTN_TEXT_DISABLED;
        } else if (selected) {
            fill = RGB(255, 232, 170);
            border = COL_SELECT;
            borderW = 3;
        } else {
            fill = color == 0 ? COL_RED_CELL : COL_BLUE_CELL;
            border = hover ? COL_GOLD : sideColor;
            if (hover) borderW = 3;
        }
        setfillcolor(fill);
        setlinecolor(border);
        setlinestyle(PS_SOLID, borderW);
        fillcircle(cx, cy, 28);
        drawTextCentered(cx, cy - 1, std::to_wstring(num), textCol, 24, true);
    }

    drawTextAt(px, 398, L"已放置 " + std::to_wstring(placedCount) + L" / 6",
        complete ? COL_OK : COL_SUBTEXT, 16, true);
    if (complete)
        drawTextRight(right, 398, L"布局完成，请确认", COL_OK, 15, true);

    addButton(600, 436, 116, 46, L"随机布局", "layout_random");
    addButton(724, 436, 116, 46, L"清空", "layout_clear");
    addButton(848, 436, 116, 46, L"确认", "layout_confirm", complete, true);
    addButton(600, 498, 160, 42, L"保存进度", "layout_save");
    drawTextAt(778, 508, L"可在“继续游戏”读取", COL_SUBTEXT, 14, false);

    drawWrapped(px, 554, 364,
        L"点击已放置的格子可清除该数字",
        COL_SUBTEXT, 15, false, 21);

    if (message.empty())
        drawHintBar(L"布局操作：先点右侧棋子，再点棋盘上的淡色初始格；点已放置的棋子可清除。", COL_TEXT);
    else
        drawHintBar(message, messageError ? COL_ERR : COL_INFO);
}

void App::renderPlaying()
{
    refreshSnapshot();
    renderHeader();
    const GameConfig& cfg = engine.config();
    bool finished = (snap.phase == Phase::Finished);
    bool moving = (snap.phase == Phase::Moving);
    int hoverR = -1, hoverC = -1;
    if (!finished) boardPointToCell(mouseX, mouseY, hoverR, hoverC);

    bool humanTurn = moving && snap.turnColor >= 0 &&
        cfg.players[snap.turnColor].type == PlayerType::Human;
    int selR = (humanTurn && selectedRow >= 0) ? selectedRow : -1;
    int selC = (humanTurn && selectedCol >= 0) ? selectedCol : -1;
    const std::vector<rules::Move>* targets =
        (humanTurn && !legalTargets.empty()) ? &legalTargets : nullptr;

    drawBoardSurface(snap.board, selR, selC, targets, snap.hasLastMove, snap.lastMove, hoverR, hoverC);

    drawPanelBackground();
    int px = PANEL_X + 20;
    int right = PANEL_X + PANEL_W - 20;

    // 双方身份与回合
    for (int color = 0; color < 2; ++color) {
        int y = 102 + color * 36;
        COLORREF side = color == 0 ? COL_RED : COL_BLUE;
        COLORREF sideDark = color == 0 ? COL_RED_DARK : COL_BLUE_DARK;
        setfillcolor(side);
        solidcircle(px + 10, y + 14, 9);
        drawTextAt(px + 28, y, (color == 0 ? L"红方 · " : L"蓝方 · ") + playerLabelW(cfg, color),
            COL_TEXT, 18, true);
        if (moving && snap.turnColor == color)
            drawTextRight(right, y + 2, L"● 行动中", sideDark, 16, true);
        else if (finished && snap.winner == color)
            drawTextRight(right, y + 2, L"★ 胜方", sideDark, 16, true);
    }
    setlinecolor(COL_GRID);
    setlinestyle(PS_SOLID, 1);
    line(px, 174, right, 174);

    // 骰子与可走棋子
    drawTextAt(px, 186, L"骰子", COL_SUBTEXT, 15, true);
    int dice = moving ? snap.dice : 0;
    drawDice(px + 4, 208, 72, dice);
    drawTextAt(px + 100, 206, L"可走棋子", COL_SUBTEXT, 15, true);
    if (moving && !snap.allowedNumbers.empty()) {
        std::wstring numbers;
        for (size_t i = 0; i < snap.allowedNumbers.size(); ++i) {
            if (i > 0) numbers += L" / ";
            numbers += std::to_wstring(snap.allowedNumbers[i]);
        }
        drawTextAt(px + 100, 232, numbers + L" 号", COL_TEXT, 28, true);
    } else {
        drawTextAt(px + 100, 232, L"—", COL_SUBTEXT, 28, true);
    }
    drawTextAt(px + 100, 268, moving ? L"" : L"", COL_SUBTEXT, 14, false);
    line(px, 296, right, 296);

    // 上一步
    drawTextAt(px, 308, L"上一步", COL_SUBTEXT, 15, true);
    if (snap.hasLastMove) {
        drawTextAt(px, 328, moveSummaryW(snap.board, snap.lastMove, -1), COL_TEXT, 18, true);
    } else {
        drawTextAt(px, 328, L"暂无", COL_SUBTEXT, 18, true);
    }

    // 状态与消息
    drawTextAt(px, 366, L"状态", COL_SUBTEXT, 15, true);
    int yAfterStatus = 388 + drawWrapped(px, 388, right - px, widen(snap.statusText),
        COL_TEXT, 17, true, 23);
    if (!message.empty()) {
        drawWrapped(px, yAfterStatus + 4, right - px, message,
            messageError ? COL_ERR : COL_INFO, 15, false, 21);
    }

    if (!finished) {
        addButton(600, 540, 116, 44, L"悔棋", "play_undo", snap.canUndo);
        addButton(724, 540, 116, 44, L"保存", "play_save", moving);
        addButton(848, 540, 116, 44, L"导出", "play_export", moving);
    }

    std::wstring hint;
    if (finished) hint = L"对局结束";
    else if (humanTurn) {
        if (selectedRow >= 0)
            hint = L"已选中棋子：点击绿色目标格落子；点击其他位置可取消或改选。";
        else
            hint = L"走子操作：先点击高亮的己方可走棋子，再点击出现的绿色目标格。";
    } else {
        hint = L"当前为电脑回合，请稍候…";
    }
    drawHintBar(hint, COL_TEXT);

    if (finished) {
        int l = 232, t = 150, r = 792, b = 530;
        setfillcolor(COL_SHADOW);
        solidroundrect(l + 5, t + 6, r + 5, b + 6, 18, 18);
        fillRoundRect(l, t, r, b, 18, COL_CARD, COL_GOLD, 3);
        drawTextCentered(512, t + 34, L"对局结束", COL_SUBTEXT, 20, true);
        std::wstring winnerText;
        COLORREF winnerCol = COL_TEXT;
        if (snap.winner == 0) { winnerText = L"红方获胜"; winnerCol = COL_RED_DARK; }
        else if (snap.winner == 1) { winnerText = L"蓝方获胜"; winnerCol = COL_BLUE_DARK; }
        else if (snap.winner == 2) { winnerText = L"平局"; winnerCol = COL_TEXT; }
        else { winnerText = L"对局结束"; winnerCol = COL_TEXT; }
        drawTextCentered(512, t + 84, winnerText, winnerCol, 40, true);

        std::wstring reasonText;
        if (snap.finishReason.empty()) {
            reasonText = L"对局已结束";
        } else if (snap.winner == 2 && snap.finishReason == "平局") {
            reasonText = L"结束原因：双方未能分出胜负";
        } else if (snap.winner == 0 || snap.winner == 1) {
            reasonText = L"获胜原因：" + widen(snap.finishReason);
        } else {
            reasonText = L"结束原因：" + widen(snap.finishReason);
        }
        drawWrappedCentered(512, t + 146, 480, reasonText, COL_TEXT, 19, false, 26);

        drawTextAt(l + 92, t + 208, L"红方：" + playerLabelW(cfg, 0), COL_RED_DARK, 17, true);
        drawTextAt(l + 92, t + 238, L"蓝方：" + playerLabelW(cfg, 1), COL_BLUE_DARK, 17, true);
        drawTextCentered(512, t + 274, L"共 " + std::to_wstring(engine.movesPlayed()) + L" 步", COL_SUBTEXT, 15, false);

        addButton(l + 28, t + 300, 116, 46, L"再来一局", "result_again", true, true);
        addButton(l + 154, t + 300, 116, 46, L"导出对局", "result_export");
        addButton(l + 280, t + 300, 116, 46, L"回放本局", "result_replay");
        addButton(l + 406, t + 300, 116, 46, L"返回主菜单", "result_menu");
    }
}

void App::renderReplay()
{
    renderHeader();
    if (replayData.frames.empty()) {
        drawTextCentered(512, 340, L"暂无可回放的对局", COL_SUBTEXT, 20, true);
        addButton(600, 532, 170, 44, L"返回", "replay_back");
        return;
    }
    int last = (int)replayData.frames.size() - 1;
    if (replayIndex < 0) replayIndex = 0;
    if (replayIndex > last) replayIndex = last;
    const ReplayFrame& frame = replayData.frames[(size_t)replayIndex];

    drawBoardSurface(frame.board, -1, -1, nullptr, frame.hasMove, frame.move, -1, -1);

    int totalMoves = 0;
    for (const ReplayFrame& f : replayData.frames)
        if (f.hasMove) ++totalMoves;
    int currentStep = 0;
    for (int i = 0; i <= replayIndex; ++i)
        if (replayData.frames[(size_t)i].hasMove) ++currentStep;

    // 棋盘下方工具栏
    addButton(40, 618, 80, 42, L"|< 首步", "replay_first", replayIndex > 0);
    addButton(128, 618, 88, 42, L"< 上一步", "replay_prev", replayIndex > 0);
    addButton(224, 618, 96, 42, replayPlaying ? L"暂停" : L"播放", "replay_toggle", last > 0, true);
    addButton(328, 618, 88, 42, L"下一步 >", "replay_next", replayIndex < last);
    addButton(424, 618, 96, 42, L"末步 >|", "replay_last", replayIndex < last);
    drawTextAt(40, 672, L"空格 播放/暂停 · ←/→ 单步 · Esc 返回", COL_SUBTEXT, 14, false);

    drawPanelBackground();
    int px = PANEL_X + 20;
    int right = PANEL_X + PANEL_W - 20;
    drawTextAt(px, 104, L"对局回放", COL_TEXT, 24, true);

    std::wstring progress;
    if (replayIndex == 0) progress = L"进度：初始布局";
    else if (frame.hasMove)
        progress = L"进度：第 " + std::to_wstring(currentStep) + L" / " + std::to_wstring(totalMoves) + L" 步";
    else
        progress = L"进度：第 " + std::to_wstring(currentStep) + L" / " + std::to_wstring(totalMoves) + L" 步（终局）";
    drawTextAt(px, 146, progress, COL_TEXT, 18, true);

    setlinecolor(COL_GRID);
    setlinestyle(PS_SOLID, 1);
    line(px, 180, right, 180);
    auto joinLayout = [](const int perm[6]) {
        std::wstring s;
        for (int i = 0; i < 6; ++i) {
            if (i > 0) s += L" ";
            s += std::to_wstring(perm[i]);
        }
        return s;
    };
    drawTextAt(px, 194, L"红方布局：" + joinLayout(replayData.redLayout), COL_RED_DARK, 16, true);
    drawTextAt(px, 222, L"蓝方布局：" + joinLayout(replayData.blueLayout), COL_BLUE_DARK, 16, true);
    line(px, 250, right, 250);

    drawTextAt(px, 264, L"本着信息", COL_SUBTEXT, 15, true);
    std::wstring mover = L"移动方：";
    if (frame.color == 0) mover += L"红方";
    else if (frame.color == 1) mover += L"蓝方";
    else mover += L"—";
    drawTextAt(px, 288, mover, COL_TEXT, 17, true);
    drawTextAt(px, 316, L"骰子：" + (frame.dice >= 1 && frame.dice <= 6
        ? std::to_wstring(frame.dice) : std::wstring(L"—")), COL_TEXT, 17, true);
    std::wstring moveText = L"着法：";
    if (frame.hasMove) moveText += moveSummaryW(frame.board, frame.move, frame.color);
    else if (replayIndex == 0) moveText += L"初始布局";
    else moveText += L"—";
    int y = 344 + drawWrapped(px, 344, right - px, moveText, COL_TEXT, 17, true, 25);
    if (frame.winner == 0 || frame.winner == 1 || frame.winner == 2) {
        std::wstring resultText = frame.winner == 0 ? L"结果：红方获胜"
            : (frame.winner == 1 ? L"结果：蓝方获胜" : L"结果：平局");
        drawTextAt(px, y + 8, resultText, COL_GOLD, 18, true);
        y += 36;
    }
    if (!frame.err.empty()) {
        y += drawWrapped(px, y + 4, right - px, L"异常 / 判定：" + widen(frame.err),
            COL_ERR, 15, false, 22);
    }

    drawWrapped(px, 492, right - px,
        L"快捷键：空格 播放/暂停，←/→ 上一步/下一步，Esc 返回。",
        COL_SUBTEXT, 14, false, 20);

    std::wstring speedLabel;
    if (replaySpeed <= 0) speedLabel = L"速度 0.5x";
    else if (replaySpeed == 1) speedLabel = L"速度 1x";
    else speedLabel = L"速度 2x";
    addButton(600, 532, 170, 44, speedLabel, "replay_speed");
    addButton(794, 532, 170, 44, replayReturn == Screen::ReplayList ? L"返回列表" : L"返回", "replay_back");
}

void App::renderLists(Screen screen)
{
    renderHeader();
    bool isSave = (screen == Screen::SaveList);
    drawTextAt(160, 92, isSave ? L"继续游戏（存档）" : L"对局回放", COL_TEXT, 26, true);
    drawTextAt(160, 126, isSave ? L"存档目录：saves/" : L"回放目录：replays/", COL_SUBTEXT, 14, false);
    drawTextRight(864, 104, L"共 " + std::to_wstring(listItems.size()) + L" 条", COL_SUBTEXT, 15, false);

    if (listItems.empty()) {
        std::wstring emptyText = listError.empty()
            ? (isSave ? L"暂无存档，回到主菜单开始新对局吧" : L"暂无回放，完成对局后可在结算页导出")
            : listError;
        drawTextCentered(512, 350, emptyText, listError.empty() ? COL_SUBTEXT : COL_ERR, 18, false);
    } else {
        for (int slot = 0; slot < LIST_VISIBLE; ++slot) {
            int idx = listScroll + slot;
            if (idx >= (int)listItems.size()) break;
            const GameFileInfo& item = listItems[(size_t)idx];
            int y = LIST_Y + slot * LIST_ROW_H;
            bool hover = mouseX >= LIST_X && mouseX < LIST_X + LIST_W &&
                mouseY >= y && mouseY < y + LIST_ROW_H;
            fillRoundRect(LIST_X, y + 2, LIST_X + LIST_W, y + LIST_ROW_H - 2, 8,
                hover ? RGB(255, 247, 228) : COL_PANEL,
                hover ? COL_GOLD : COL_GRID, hover ? 2 : 1);
            std::wstring title = item.savedAt.empty() ? widen(item.fileName) : widen(item.savedAt);
            drawTextAt(LIST_X + 16, y + 6, title, COL_TEXT, 16, true);
            std::wstring status;
            if (item.finished) {
                if (item.winner == 0) status = L"已结束 · 红方胜";
                else if (item.winner == 1) status = L"已结束 · 蓝方胜";
                else status = L"已结束 · 平局";
            } else {
                status = L"进行中";
            }
            drawTextRight(LIST_X + LIST_W - 16, y + 7, status,
                item.finished ? COL_SUBTEXT : COL_OK, 15, true);
            drawTextAt(LIST_X + 16, y + 27, widen(item.summary), COL_SUBTEXT, 14, false);
            drawTextRight(LIST_X + LIST_W - 16, y + 28, widen(item.fileName), RGB(160, 148, 134), 12, false);
        }
    }

    int maxScroll = std::max(0, (int)listItems.size() - LIST_VISIBLE);
    bool hasPage = maxScroll > 0;
    addButton(160, 596, 120, 42, L"刷新列表", "list_refresh");
    if (hasPage) {
        addButton(292, 596, 88, 42, L"上翻", "list_prev", listScroll > 0);
        addButton(388, 596, 88, 42, L"下翻", "list_next", listScroll < maxScroll);
        int page = listScroll / LIST_VISIBLE + 1;
        int pages = ((int)listItems.size() + LIST_VISIBLE - 1) / LIST_VISIBLE;
        drawTextAt(492, 608, L"第 " + std::to_wstring(page) + L" / " + std::to_wstring(pages) + L" 页 · 滚轮可滚动",
            COL_SUBTEXT, 14, false);
    }
    addButton(744, 596, 120, 42, L"返回主菜单", "list_back");
    if (!listItems.empty() && !listError.empty())
        drawTextAt(160, 656, listError, COL_ERR, 15, false);
    else
        drawTextAt(160, 656, L"翻页浏览更多", COL_SUBTEXT, 14, false);
}

void App::renderHelp()
{
    renderHeader(false);
    setfillcolor(COL_SHADOW);
    solidroundrect(125, 94, 909, 674, 16, 16);
    fillRoundRect(120, 88, 904, 668, 16, COL_PANEL, COL_GRID, 2);

    struct HelpPage {
        const wchar_t* title;
        std::vector<const wchar_t*> items;
    };
    static const HelpPage pages[3] = {
        {
            L"规则说明",
            {
                L"棋盘为 5×5。红方从左上出发，可向右、下、右下走一格；蓝方从右下出发，可向左、上、左上走一格。",
                L"红方目标角是 (4,4)，蓝方目标角是 (0,0)。棋子到达目标角，或吃光对方所有棋子即获胜。",
                L"每回合掷骰子 1~6：若己方对应编号棋子还在，必须移动它；否则可选编号小于骰子且最接近的棋子，或编号大于骰子且最接近的棋子。",
                L"每次移动只能沿允许方向走一格。目标格无论有己方还是对方棋子，都会被无条件吃掉并占据。",
                L"开局时双方各自在 6 个初始格内排列 1~6 号棋子。"
            }
        },
        {
            L"操作说明",
            {
                L"对局设置：选择玩家对战或人机对战；人机模式可选我方红/蓝方、电脑难度和电脑是否随机布局。",
                L"布局阶段：先点右侧数字，再点棋盘淡色初始格放置；点已放置格可清除；随机布局可一键填满，确认提交。",
                L"走子阶段：点击可走棋子（右侧显示可走编号），再点击绿色目标格完成移动；点击其他位置取消或改选。",
                L"悔棋（Ctrl+Z）：只能在自己回合使用；玩家对战撤销一步，人机对战撤销你的上一步和电脑的回应。",
                L"保存（saves/）与导出（replays/）：对局中可保存进度，对局中或结算页可导出回放；从主菜单的继续游戏/对局回放读取。",
                L"Esc：子页面返回或从对局返回主菜单（未结束会先确认）；回放页支持空格播放/暂停、左右方向键单步。"
            }
        },
        {
            L"难度设置与存档说明",
            {
                L"简单：搜索深度 1，并含一定概率随机选步。",
                L"普通：搜索深度 3，含少量随机选步。",
                L"困难：搜索深度 5 的期望最大化搜索。",
                L"存档目录 saves/、回放目录 replays/ 位于 EinsteinGo.exe 同目录。"
                // L"命令行还支持 --selftest 与 --simulate。"
            }
        }
    };

    const HelpPage& page = pages[helpPage];
    drawTextAt(156, 108, page.title, COL_TEXT, 26, true);
    drawTextRight(868, 116, L"第 " + std::to_wstring(helpPage + 1) + L" / 3 页", COL_SUBTEXT, 15, false);
    setlinecolor(COL_GRID);
    setlinestyle(PS_SOLID, 1);
    line(156, 148, 868, 148);

    int y = 166;
    int maxWidth = 700;
    for (const wchar_t* raw : page.items) {
        y += drawWrapped(156, y, maxWidth, std::wstring(L"· ") + raw, COL_TEXT, 16, false, 27);
        y += 7;
        if (y > 566) break;
    }

    addButton(276, 604, 136, 44, L"上一页", "help_prev", helpPage > 0);
    addButton(430, 604, 136, 44, L"下一页", "help_next", helpPage < 2);
    addButton(744, 604, 124, 44, L"返回", "help_back");
}

void App::renderAll()
{
    buttons.clear();
    setbkmode(TRANSPARENT);
    setfillcolor(COL_BG);
    solidrectangle(0, 0, WIN_W, WIN_H);

    switch (current) {
    case Screen::Menu: renderMenu(); break;
    case Screen::Setup: renderSetup(); break;
    case Screen::Layout: renderLayout(); break;
    case Screen::Playing: renderPlaying(); break;
    case Screen::Replay: renderReplay(); break;
    case Screen::SaveList: renderLists(Screen::SaveList); break;
    case Screen::ReplayList: renderLists(Screen::ReplayList); break;
    case Screen::Help: renderHelp(); break;
    }

    size_t baseCount = buttons.size();
    if (confirmMenu) {
        addButton(336, 372, 160, 46, L"取消", "confirm_no");
        addButton(528, 372, 160, 46, L"确定返回", "confirm_yes", true, true);
    }
    for (size_t i = 0; i < baseCount; ++i)
        drawButton(buttons[i], mouseX, mouseY);
    if (confirmMenu) drawConfirmCard();
    for (size_t i = baseCount; i < buttons.size(); ++i)
        drawButton(buttons[i], mouseX, mouseY);
    if (thinking) drawThinkingOverlay();
}

void App::renderToScreen()
{
    if (!g_canvas) {
        renderAll();
        return;
    }
    SetWorkingImage(g_canvas);
    applyCanvasMapping();
    setbkcolor(COL_BG);
    setbkmode(TRANSPARENT);
    renderAll();
    SetMapMode(g_canvasHdc, MM_TEXT);
    SetWorkingImage(nullptr);
    putimage(0, 0, g_canvas);
}

} // namespace

int runUi()
{
#ifndef _DEBUG
    ShowWindow(GetConsoleWindow(), SW_HIDE);
#endif
    typedef BOOL(WINAPI* SetProcessDPIAwareFn)();
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        auto fn = (SetProcessDPIAwareFn)GetProcAddress(user32, "SetProcessDPIAware");
        if (fn) fn();
    }

    double scale = querySystemDpiScale();
    g_physW = (int)std::lround(WIN_W * scale);
    g_physH = (int)std::lround(WIN_H * scale);

    initgraph(g_physW, g_physH);
    HWND hwnd = GetHWnd();
    SetWindowTextW(hwnd, L"爱因斯坦棋 · EinsteinGo");

    RECT work{};
    RECT wr{};
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0) && GetWindowRect(hwnd, &wr)) {
        int ww = wr.right - wr.left;
        int wh = wr.bottom - wr.top;
        int x = work.left + ((work.right - work.left) - ww) / 2;
        int y = work.top + ((work.bottom - work.top) - wh) / 2;
        if (x < work.left) x = work.left;
        if (y < work.top) y = work.top;
        SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    IMAGE canvas(g_physW, g_physH);
    g_canvas = &canvas;
    g_canvasHdc = GetImageHDC(&canvas);

    App app;
    app.refreshSnapshot();

    while (app.running) {
        ExMessage msg;
        while (peekmessage(&msg, EX_MOUSE | EX_KEY)) {
            app.handleMessage(msg);
        }
        app.update();
        app.renderToScreen();
        Sleep(10);
    }

    g_canvas = nullptr;
    g_canvasHdc = nullptr;
    closegraph();
    return 0;
}
