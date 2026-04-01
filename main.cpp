#include <windows.h>
#include <stdio.h>
#include <time.h>
#include <string.h>
#include <stdlib.h>
#include <vector>
#include <algorithm>

#define ID_TIMER 1
#define ITEM_HEIGHT 31
#define HOUR_WIDTH 60
#define HEADER_HEIGHT 50
#define LEFT_MARGIN 0
#define LEFT_BLANK 300
#define RIGHT_BLANK 300

struct TimelineItem {
    int id;
    int hour;
    int minute;
    int endHour;
    int endMinute;
    WCHAR text[256];
    int colorIndex;
    TimelineItem* next;
};

int g_colors[6][3] = {
    {0, 49, 82},      // Prussian Blue #003152
    {129, 216, 207}, // Tiffany Blue #81D8CF
    {0, 47, 167},    // Klein Blue #002FA7
    {144, 0, 33},    // Burgundy Red #900021
    {1, 132, 127},   // Mars Green #01847F
    {64, 224, 208}   // Turquoise #40E0D0
};

TimelineItem* g_items = NULL;
int g_nextId = 1;
int g_scrollX = 0;
int g_totalHours = 42;  // 8:00到23:59约16小时，23:59后留约100px空白
#define TIME_START_HOUR 8
int g_dragging = 0;
int g_draggingItem = 0;
int g_startX = 0;
int g_startScrollX = 0;
int g_dragItemStartMinutes = 0;
HWND g_hwnd;
int g_editId = -1;
WCHAR g_editText[256] = {0};
int g_pinned = 0;
int g_locked = 1;
int g_initialWidth = 0;
#define MIN_WIDTH (HOUR_WIDTH / 6)
#define CODEPAGE 65001
#define BASE_MIN_WIDTH (HOUR_WIDTH / 6)
int g_zoomLevel = 100;
inline int GetMinWidth() { return BASE_MIN_WIDTH * g_zoomLevel / 100; }

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
INT_PTR CALLBACK AddDialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

int g_selectingRange = 0;
int g_selStartAbs = -1;
int g_selEndAbs = -1;
WCHAR g_pendingTextSel[256] = {0};
int g_marqueePhase = 0;

// 语言设置：0=中文，1=英文
int g_lang = 0;

// 字符串表 [中文, 英文]
const wchar_t* const g_strings[][2] = {
    // 菜单
    {L"添加新条目", L"Add New Item"},           // 0
    {L"删除当前条目", L"Delete Current"},       // 1
    {L"删除所有条目", L"Delete All"},            // 2
    {L"滚动到当前时间", L"Scroll to Now"},       // 3
    {L"恢复初始值", L"Reset View"},              // 4
    {L"取消置顶", L"Unpin"},                    // 5
    {L"置顶", L"Pin"},                          // 6
    {L"置屏幕顶部", L"Top"},                     // 7
    {L"置屏幕底部", L"Bottom"},                  // 8
    {L"退出", L"Exit"},                         // 9
    {L"切换到English", L"Switch to English"},   // 10
    {L"切换到中文", L"Switch to Chinese"},      // 11
    // 对话框
    {L"添加时间段", L"Add Time Slot"},           // 12
    {L"拖动选择时间段（起点到终点）:", L"Drag to select time range:"},  // 13
    {L"起点时间", L"Start"},                    // 14
    {L"终点时间", L"End"},                      // 15
    {L"名称", L"Name"},                         // 16
    {L"确定", L"OK"},                           // 17
    {L"取消", L"Cancel"},                       // 18
    // 提示消息
    {L"时间段最长为2小时", L"Maximum 2 hours"},                           // 19
    {L"该时间段与现有条目重叠，无法添加", L"Overlaps with existing item"}, // 20
    {L"开始时间必须晚于当前时间", L"Start must be in the future"},         // 21
    {L"结束时间必须早于00:00", L"End must be before 00:00"},              // 22
    {L"结束时间必须晚于开始时间", L"End must be after start"},            // 23
    {L"[是] 编辑  [否] 删除", L"[Yes] Edit  [No] Delete"},               // 24
    {L"编辑条目", L"Edit Item"},                 // 25
    {L"提示", L"Warning"},                      // 26
};

inline const wchar_t* L(int id) { return g_strings[id][g_lang]; }

TimelineItem* AddItem(int hour, int minute, const WCHAR* text) {
    TimelineItem* item = (TimelineItem*)malloc(sizeof(TimelineItem));
    item->id = g_nextId++;
    item->hour = hour;
    item->minute = minute;
    item->endHour = hour;
    item->endMinute = minute;
    wcsncpy(item->text, text, 255);
    item->text[255] = 0;
    item->colorIndex = rand() % 6;
    item->next = g_items;
    g_items = item;
    return item;
}

TimelineItem* AddItemWithEnd(int startHour, int startMinute, const WCHAR* text, int endHour, int endMinute) {
    TimelineItem* item = (TimelineItem*)malloc(sizeof(TimelineItem));
    item->id = g_nextId++;
    item->hour = startHour;
    item->minute = startMinute;
    item->endHour = endHour;
    item->endMinute = endMinute;

    // 确保text缓冲区清零
    memset(item->text, 0, sizeof(item->text));
    // 安全复制文本
    int i = 0;
    while (text[i] != 0 && i < 254) {
        item->text[i] = text[i];
        i++;
    }
    item->text[i] = 0;  // 确保null终止
    // 确保与前一个条目颜色不同
    int prevColor = -1;
    if (g_items != NULL) {
        prevColor = g_items->colorIndex;
    }
    do {
        item->colorIndex = rand() % 6;
    } while (item->colorIndex == prevColor && prevColor != -1);
    item->next = g_items;
    g_items = item;
    return item;
}

// 检查时间范围是否与现有条目重叠（排除指定id的条目，用于拖动时检查）
BOOL HasOverlap(int startHour, int startMin, int endHour, int endMin, int excludeId) {
    int s = startHour * 60 + startMin;
    int e = endHour * 60 + endMin;
    if (s >= e) return TRUE;  // 无效范围

    TimelineItem* p = g_items;
    while (p) {
        if (p->id != excludeId) {
            int ps = p->hour * 60 + p->minute;
            int pe = p->endHour * 60 + p->endMinute;
            // 检查是否重叠：开始时间小于结束时间 且 结束时间大于开始时间
            if (s < pe && e > ps) {
                return TRUE;  // 有重叠
            }
        }
        p = p->next;
    }
    return FALSE;  // 无重叠
}

void DeleteItem(int id) {
    TimelineItem** pp = &g_items;
    while (*pp) {
        if ((*pp)->id == id) {
            TimelineItem* toDelete = *pp;
            *pp = (*pp)->next;
            free(toDelete);
            return;
        }
        pp = &(*pp)->next;
    }
}

TimelineItem* FindItemById(int id) {
    TimelineItem* p = g_items;
    while (p) {
        if (p->id == id) return p;
        p = p->next;
    }
    return NULL;
}

void DrawTimeline(HDC hdc, RECT* rc) {
    SetBkMode(hdc, TRANSPARENT);

    HBRUSH bgBrush = CreateSolidBrush(RGB(253, 246, 227));
    FillRect(hdc, rc, bgBrush);
    DeleteObject(bgBrush);

    // 计算8:00线和当前时间线（跑马灯）的位置
    SYSTEMTIME st;
    GetLocalTime(&st);
    int minWidth = GetMinWidth();
    int currentMinutes = (st.wHour - TIME_START_HOUR + 24) % 24 * 60 + st.wMinute;
    float exactX = LEFT_MARGIN + LEFT_BLANK + (currentMinutes + st.wSecond / 60.0f) * minWidth - g_scrollX;
    int nowX = (int)exactX;
    int x8 = LEFT_MARGIN + LEFT_BLANK - g_scrollX;  // 8:00线位置

    // 置灰8:00线右边到跑马灯线左边的区域（过去时间区域）
    if (nowX > x8 + 50) {
        RECT grayRect = {x8, HEADER_HEIGHT - 50, nowX, rc->bottom};
        HBRUSH grayBrush = CreateSolidBrush(RGB(160, 160, 160));
        FillRect(hdc, &grayRect, grayBrush);
        DeleteObject(grayBrush);
    }

    HFONT hFont = CreateFontW(20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    HFONT oldFont = (HFONT)SelectObject(hdc, hFont);

    SetTextColor(hdc, RGB(80, 80, 80));

    int endMinutesGrid = (24 - TIME_START_HOUR) * 60;
    for (int m = 0; m <= endMinutesGrid; m += 10) {
        int x = LEFT_MARGIN + LEFT_BLANK + m * minWidth - g_scrollX;
        if (x < -minWidth || x > rc->right) continue;

        int hour = m / 60;
        int minute = m % 60;
        int isHour = (minute == 0);
        int isHalfHour = (minute == 30);
        int displayHour = (TIME_START_HOUR + hour) % 24;

        if (isHour) {
            HPEN gridPen = CreatePen(PS_SOLID, 2, RGB(255, 0, 0));
            HPEN oldPen = (HPEN)SelectObject(hdc, gridPen);
            MoveToEx(hdc, x, 0, NULL);
            LineTo(hdc, x, rc->bottom);
            SelectObject(hdc, oldPen);
            DeleteObject(gridPen);

            HFONT hourFont = CreateFontW(24, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            HFONT oldHourFont = (HFONT)SelectObject(hdc, hourFont);
            WCHAR timeBuf[32];
            swprintf(timeBuf, 32, L"%02d点", displayHour);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(80, 80, 80));
            RECT textRect = {x - 30, rc->bottom - 25, x + 30, rc->bottom - 5};
            DrawTextW(hdc, timeBuf, -1, &textRect, DT_CENTER | DT_BOTTOM);
            SelectObject(hdc, oldHourFont);
            DeleteObject(hourFont);
        } else if (isHalfHour) {
            HPEN gridPen = CreatePen(PS_SOLID, 1, RGB(180, 130, 130));
            HPEN oldPen = (HPEN)SelectObject(hdc, gridPen);
            int halfStart = rc->bottom / 2;
            MoveToEx(hdc, x, halfStart, NULL);
            LineTo(hdc, x, rc->bottom);
            SelectObject(hdc, oldPen);
            DeleteObject(gridPen);
            HFONT halfFont = CreateFontW(20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            HFONT oldHalfFont = (HFONT)SelectObject(hdc, halfFont);
            WCHAR halfBuf[32];
            swprintf(halfBuf, 32, L"%02d点半", displayHour);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(120, 100, 100));
            RECT halfRect = {x - 30, rc->bottom - 20, x + 30, rc->bottom};
            DrawTextW(hdc, halfBuf, -1, &halfRect, DT_CENTER | DT_BOTTOM);
            SelectObject(hdc, oldHalfFont);
            DeleteObject(halfFont);
        } else {
            HPEN gridPen = CreatePen(PS_SOLID, 1, RGB(200, 160, 160));
            HPEN oldPen = (HPEN)SelectObject(hdc, gridPen);
            int fullTop = 0;
            int fullBottom = rc->bottom;
            int quarterStart = (fullBottom * 3) / 4;
            MoveToEx(hdc, x, quarterStart, NULL);
            LineTo(hdc, x, fullBottom);
            SelectObject(hdc, oldPen);
            DeleteObject(gridPen);
        }
    }

    if (g_selectingRange && g_selStartAbs != -1) {
        int absStart = TIME_START_HOUR * 60;
        int s = g_selStartAbs;
        int e = (g_selEndAbs == -1) ? g_selStartAbs : g_selEndAbs;
        if (s > e) { int t = s; s = e; e = t; }
        int sx = LEFT_MARGIN + LEFT_BLANK + (s - absStart) * minWidth - g_scrollX;
        int ex = LEFT_MARGIN + LEFT_BLANK + (e - absStart) * minWidth - g_scrollX;
        if (sx < 0) sx = 0;
        if (ex > rc->right) ex = rc->right;

        // 先绘制正常选择区域
        RECT selRect = {sx, HEADER_HEIGHT - 50, ex, rc->bottom};
        HBRUSH selBrush = CreateSolidBrush(RGB(220, 235, 255));
        FillRect(hdc, &selRect, selBrush);
        DeleteObject(selBrush);

        // 绘制与现有条目重叠的部分，使用条目颜色并添加斜杠图案表示禁用
        TimelineItem* item = g_items;
        while (item) {
            int itemStart = (item->hour - TIME_START_HOUR + 24) % 24 * 60 + item->minute;
            int itemEnd = (item->endHour - TIME_START_HOUR + 24) % 24 * 60 + item->endMinute;

            // 计算重叠范围
            int overlapStart = (s > itemStart) ? s : itemStart;
            int overlapEnd = (e < itemEnd) ? e : itemEnd;

            if (overlapStart < overlapEnd) {
                int ox1 = LEFT_MARGIN + LEFT_BLANK + (overlapStart - absStart) * minWidth - g_scrollX;
                int ox2 = LEFT_MARGIN + LEFT_BLANK + (overlapEnd - absStart) * minWidth - g_scrollX;
                if (ox1 < 0) ox1 = 0;
                if (ox2 > rc->right) ox2 = rc->right;

                if (ox1 < ox2) {
                    int* c = g_colors[item->colorIndex];
                    HBRUSH itemBrush = CreateSolidBrush(RGB(c[0], c[1], c[2]));
                    RECT overlapRect = {ox1, HEADER_HEIGHT - 50, ox2, rc->bottom};
                    FillRect(hdc, &overlapRect, itemBrush);
                    DeleteObject(itemBrush);

                    // 添加斜杠图案表示禁用区域
                    HPEN hatchPen = CreatePen(PS_DOT, 1, RGB(200, 200, 200));
                    HPEN oldPen = (HPEN)SelectObject(hdc, hatchPen);
                    for (int lineX = ox1; lineX < ox2; lineX += 8) {
                        MoveToEx(hdc, lineX, HEADER_HEIGHT - 50, NULL);
                        LineTo(hdc, lineX + 20, rc->bottom);
                    }
                    SelectObject(hdc, oldPen);
                    DeleteObject(hatchPen);
                }
            }
            item = item->next;
        }

        // 绘制选择边框
        HPEN edgePen = CreatePen(PS_SOLID, 2, RGB(100, 150, 220));
        HPEN oldPen = (HPEN)SelectObject(hdc, edgePen);
        MoveToEx(hdc, sx, HEADER_HEIGHT - 50, NULL);
        LineTo(hdc, sx, rc->bottom);
        MoveToEx(hdc, ex, HEADER_HEIGHT - 50, NULL);
        LineTo(hdc, ex, rc->bottom);
        SelectObject(hdc, oldPen);
        DeleteObject(edgePen);
    }

    TimelineItem* item = g_items;
    while (item) {
        int itemOffset = (item->hour - TIME_START_HOUR + 24) % 24 * 60 + item->minute;
        int x = LEFT_MARGIN + LEFT_BLANK + itemOffset * minWidth - g_scrollX;
        int iy = 0;

        // 计算结束时间对应的偏移
        int endOffset = (item->endHour - TIME_START_HOUR + 24) % 24 * 60 + item->endMinute;
        int endX = LEFT_MARGIN + LEFT_BLANK + endOffset * minWidth - g_scrollX;

            if (x >= -50 && x <= rc->right + 50) {
            int* c = g_colors[item->colorIndex];
            // 矩形从起始时间到结束时间，左边缘对齐刻度
            int left = x;
            int right = endX;
            int itemWidth = right - left;

            HRGN itemRgn = CreateRoundRectRgn(left, iy, right, iy + ITEM_HEIGHT, 8, 8);
            HBRUSH fillBrush = CreateSolidBrush(RGB(c[0], c[1], c[2]));
            FillRgn(hdc, itemRgn, fillBrush);
            DeleteObject(fillBrush);
            DeleteObject(itemRgn);

            WCHAR buf[300];
            // 根据格子数量决定显示格式：只有宽度>=3个格子才显示时间
            // minWidth是1分钟的宽度，一个10分钟格子 = minWidth * 10
            int slotWidth = minWidth * 10;
            int cellCount = itemWidth / slotWidth;
            if (cellCount >= 3) {
                swprintf(buf, 300, L"%02d:%02d-%02d:%02d %ls", item->hour, item->minute, item->endHour, item->endMinute, item->text);
            } else {
                swprintf(buf, 300, L"%ls", item->text);
            }
            RECT textRect = {left + 5, iy + 2, right - 5, iy + ITEM_HEIGHT - 2};
            SetTextColor(hdc, RGB(255, 255, 255));
            DrawTextW(hdc, buf, -1, &textRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        item = item->next;
    }

    SelectObject(hdc, oldFont);
    DeleteObject(hFont);

    int yTop = 0;
    int yBottom = rc->bottom;
    int seg = 10;
    int gap = 6;
    int period = seg + gap;
    int offset = g_marqueePhase % period;
    int colors[7][3] = {
        {255, 0, 0},
        {255, 128, 0},
        {255, 255, 0},
        {0, 200, 0},
        {0, 200, 200},
        {0, 0, 255},
        {200, 0, 200}
    };
    int colorCount = 7;
    int y = yTop - offset;
    while (y < yBottom) {
        int segStart = y;
        int segEnd = y + seg;
        if (segEnd > yTop && segStart < yBottom) {
            if (segStart < yTop) segStart = yTop;
            if (segEnd > yBottom) segEnd = yBottom;
            int idx = ((y - yTop) / period + g_marqueePhase) % colorCount;
            HPEN segPen = CreatePen(PS_SOLID, 5, RGB(colors[idx][0], colors[idx][1], colors[idx][2]));
            HPEN oldPen = (HPEN)SelectObject(hdc, segPen);
            MoveToEx(hdc, nowX, segStart, NULL);
            LineTo(hdc, nowX, segEnd);
            SelectObject(hdc, oldPen);
            DeleteObject(segPen);
        }
        y += period;
    }

    // 当前时间圆点已移除

    HFONT nowFont = CreateFontW(20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
    HFONT oldNowFont = (HFONT)SelectObject(hdc, nowFont);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 0, 0));
    WCHAR timeNow[32];
    swprintf(timeNow, 32, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    RECT timeNowRect = {nowX - 30, HEADER_HEIGHT - 65, nowX + 50, HEADER_HEIGHT - 43};
    DrawTextW(hdc, timeNow, -1, &timeNowRect, DT_CENTER | DT_VCENTER);
    SelectObject(hdc, oldNowFont);
    DeleteObject(nowFont);

    HFONT titleFont = CreateFontW(20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    oldFont = (HFONT)SelectObject(hdc, titleFont);
    SetTextColor(hdc, RGB(180, 60, 60));
    RECT sundialRect = {10, 10, 100, 30};
    DrawTextW(hdc, L"Sundial", -1, &sundialRect, DT_LEFT | DT_VCENTER);
    RECT timeRect = {10, 30, 100, 50};
    WCHAR timeBuf[32];
    swprintf(timeBuf, 32, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    DrawTextW(hdc, timeBuf, -1, &timeRect, DT_LEFT | DT_VCENTER);
    SelectObject(hdc, oldFont);
    DeleteObject(titleFont);

    HRGN cornerRgn = CreateRoundRectRgn(0, 0, rc->right, rc->bottom, 20, 20);
    HRGN clientRgn = CreateRectRgn(0, 0, rc->right, rc->bottom);
    CombineRgn(clientRgn, clientRgn, cornerRgn, RGN_DIFF);
    HBRUSH cornerBrush = CreateSolidBrush(RGB(253, 246, 227));
    FillRgn(hdc, clientRgn, cornerBrush);
    DeleteObject(cornerRgn);
    DeleteObject(clientRgn);
    DeleteObject(cornerBrush);
}

int XToMinutes(int x) {
    int absStart = TIME_START_HOUR * 60;
    int minutes = absStart + (x + g_scrollX - LEFT_MARGIN - LEFT_BLANK) / GetMinWidth();
    int maxAbs = 23 * 60 + 59;
    if (minutes < absStart) minutes = absStart;
    if (minutes > maxAbs) minutes = maxAbs;
    int grid = 5;
    minutes = ((minutes + grid / 2) / grid) * grid;
    if (minutes > maxAbs) minutes = maxAbs;
    if (minutes < absStart) minutes = absStart;
    return minutes;
}

void GetDataFilePath(WCHAR* path, int size) {
    WCHAR exe[MAX_PATH];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    int len = (int)wcslen(exe);
    while (len > 0 && exe[len - 1] != L'\\') len--;
    exe[len] = 0;
    swprintf(path, size, L"%ssundial_data.txt", exe);
}

int WideToMB(const WCHAR* ws, int cp, char* out, int outSize) {
    int n = WideCharToMultiByte(cp, 0, ws, -1, out, outSize, NULL, NULL);
    if (n == 0 && outSize > 0) out[0] = 0;
    return n;
}

int MBToWide(const char* s, int cp, WCHAR* out, int outSize) {
    int n = MultiByteToWideChar(cp, 0, s, -1, out, outSize);
    if (n == 0 && outSize > 0) out[0] = 0;
    return n;
}

void SaveItems() {
    WCHAR path[MAX_PATH];
    GetDataFilePath(path, MAX_PATH);
    FILE* f = _wfopen(path, L"wb");
    if (!f) return;
    unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
    fwrite(bom, 1, 3, f);
    TimelineItem* p = g_items;
    while (p) {
        char textBuf[1024];
        WideToMB(p->text, CODEPAGE, textBuf, sizeof(textBuf));
        fprintf(f, "%d\t%d\t%d\t%d\t%d\t%s\n", p->id, p->hour, p->minute, p->endHour, p->endMinute, textBuf);
        p = p->next;
    }
    fclose(f);
}

void LoadItems() {
    WCHAR path[MAX_PATH];
    GetDataFilePath(path, MAX_PATH);
    FILE* f = _wfopen(path, L"rb");
    if (!f) return;
    int maxId = 0;
    char line[2048];
    while (fgets(line, sizeof(line), f)) {
        if ((unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF) {
            memmove(line, line + 3, strlen(line + 3) + 1);
        }
        char* ctx = NULL;
        char* t1 = strtok_s(line, "\t", &ctx);
        char* t2 = strtok_s(NULL, "\t", &ctx);
        char* t3 = strtok_s(NULL, "\t", &ctx);
        char* t4 = strtok_s(NULL, "\t", &ctx);
        char* t5 = strtok_s(NULL, "\t", &ctx);
        char* t6 = strtok_s(NULL, "\n", &ctx);
        if (!t1 || !t2 || !t3 || !t4 || !t5 || !t6) continue;
        int id = atoi(t1);
        int sh = atoi(t2);
        int sm = atoi(t3);
        int eh = atoi(t4);
        int em = atoi(t5);
        while (*t6 == '\t' || *t6 == ' ') t6++;
        // 去除结尾的\r和\n
        int len = strlen(t6);
        while (len > 0 && (t6[len-1] == '\r' || t6[len-1] == '\n')) {
            t6[--len] = 0;
        }
        WCHAR wText[1024];
        MBToWide(t6, CODEPAGE, wText, sizeof(wText) / sizeof(WCHAR));
        TimelineItem* it = AddItemWithEnd(sh, sm, wText, eh, em);
        it->id = id;
        if (id > maxId) maxId = id;
    }
    fclose(f);
    g_nextId = maxId + 1;
}

void ScrollToMinutes(int minutes) {
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    int endMinutes = (23 - TIME_START_HOUR) * 60 + 59;
        int maxScrollX = LEFT_MARGIN + LEFT_BLANK + endMinutes * GetMinWidth() + RIGHT_BLANK - rc.right;
        g_scrollX = LEFT_MARGIN + LEFT_BLANK + minutes * GetMinWidth() - 300;
    if (g_scrollX < 0) g_scrollX = 0;
    if (g_scrollX > maxScrollX) g_scrollX = maxScrollX;
}
// TODO: 重构添加条目逻辑
void ShowInputBox() {
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = AddDialogProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"TimeSlotDialog";
    RegisterClassW(&wc);

    RECT wa;
    SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0);
    // 8:00-23:50共96个10分钟格，6列16行=96
    int dlgW = 620, dlgH = 720;

    HWND dlg = CreateWindowExW(WS_EX_TOOLWINDOW, L"TimeSlotDialog", L(12),
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        (wa.right - dlgW) / 2, (wa.bottom - dlgH) / 2, dlgW, dlgH,
        g_hwnd, NULL, wc.hInstance, NULL);

    CreateWindowExW(0, L"STATIC", L(13), WS_CHILD | WS_VISIBLE,
        10, 8, 320, 25, dlg, NULL, wc.hInstance, NULL);
    CreateWindowExW(0, L"STATIC", L(14), WS_CHILD | WS_VISIBLE,
        10, 38, 50, 28, dlg, (HMENU)101, wc.hInstance, NULL);
    CreateWindowExW(0, L"STATIC", L"--:--", WS_CHILD | WS_VISIBLE,
        60, 38, 60, 28, dlg, (HMENU)111, wc.hInstance, NULL);
    CreateWindowExW(0, L"STATIC", L(15), WS_CHILD | WS_VISIBLE,
        140, 38, 50, 28, dlg, (HMENU)102, wc.hInstance, NULL);
    CreateWindowExW(0, L"STATIC", L"--:--", WS_CHILD | WS_VISIBLE,
        190, 38, 60, 28, dlg, (HMENU)112, wc.hInstance, NULL);
    CreateWindowExW(0, L"STATIC", L(16), WS_CHILD | WS_VISIBLE,
        10, 630, 50, 28, dlg, NULL, wc.hInstance, NULL);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
        60, 627, 360, 32, dlg, (HMENU)201, wc.hInstance, NULL);
    CreateWindowExW(0, L"BUTTON", L(17), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        440, 625, 80, 40, dlg, (HMENU)202, wc.hInstance, NULL);
    CreateWindowExW(0, L"BUTTON", L(18), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        530, 625, 80, 40, dlg, (HMENU)203, wc.hInstance, NULL);

    HFONT hFont = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
    EnumChildWindows(dlg, [](HWND h, LPARAM lp) {
        SendMessageW(h, WM_SETFONT, lp, TRUE);
        return TRUE;
    }, (LPARAM)hFont);

    // 手动发送 WM_INITDIALOG，因为 CreateWindowExW 不会自动发送
    SendMessageW(dlg, WM_INITDIALOG, 0, 0);

    EnableWindow(g_hwnd, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);

    MSG msg;
    while (IsWindow(dlg) && GetMessage(&msg, NULL, 0, 0)) {
        if (IsDialogMessageW(dlg, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    EnableWindow(g_hwnd, TRUE);
    DeleteObject(hFont);
}

INT_PTR CALLBACK AddDialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    static int startAbs = -1, endAbs = -1;
    static HWND hStartLbl = NULL, hEndLbl = NULL, hStartTime = NULL, hEndTime = NULL, hEdit = NULL;
    static int minSlot = 0;  // 最早可选slot

    switch (msg) {
    case WM_INITDIALOG:
    case WM_CREATE: {
        hStartLbl = GetDlgItem(hwnd, 101);
        hEndLbl = GetDlgItem(hwnd, 102);
        hStartTime = GetDlgItem(hwnd, 111);
        hEndTime = GetDlgItem(hwnd, 112);
        hEdit = GetDlgItem(hwnd, 201);
        startAbs = -1;
        endAbs = -1;

        SetWindowTextW(hStartTime, L"--:--");
        SetWindowTextW(hEndTime, L"--:--");

        // 计算当前时间对应的slot（不允许选过去的时间）
        SYSTEMTIME st;
        GetLocalTime(&st);
        int totalMin = st.wHour * 60 + st.wMinute;
        int minFrom8 = totalMin - 8 * 60;  // 相对于8:00的分钟数
        if (minFrom8 < 0) minFrom8 = 0;  // 8:00之前，最早可选8:00
        minSlot = minFrom8 / 10;
        if (minSlot > 95) minSlot = 95;  // 不能超过23:50
        return TRUE;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return TRUE;
    case WM_COMMAND: {
        UINT id = LOWORD(wParam);
        if (id == 203) {
            DestroyWindow(hwnd);
        } else if (id == 202) {
            if (startAbs >= 0 && endAbs >= 0) {
                int lo = std::min(startAbs, endAbs);
                int hi = std::max(startAbs, endAbs);
                if (hi - lo > 11) {
                    MessageBoxW(hwnd, L(19), L(26), MB_OK | MB_ICONWARNING);
                    return TRUE;
                }

                // 计算起点时间：8:00 + lo*10分钟
                int loMin = 8 * 60 + lo * 10;
                int startHour = loMin / 60;
                int startMin = loMin % 60;

                // 计算终点时间：8:00 + (hi+1)*10分钟
                int hiMin = 8 * 60 + (hi + 1) * 10;
                int endHour = hiMin / 60;
                int endMin = hiMin % 60;
                if (endHour >= 24) { endHour = 0; endMin = 0; }  // 不超过00:00

                // 检查是否与现有条目重叠
                if (HasOverlap(startHour, startMin, endHour, endMin, -1)) {
                    MessageBoxW(hwnd, L(20), L(26), MB_OK | MB_ICONWARNING);
                    return TRUE;
                }

                WCHAR name[256] = L"(无标题)";
                if (hEdit) GetWindowTextW(hEdit, name, 256);

                AddItemWithEnd(startHour, startMin, name, endHour, endMin);
                InvalidateRect(g_hwnd, NULL, FALSE);
                SaveItems();
            }
            DestroyWindow(hwnd);
        }
        return TRUE;
    }
    case WM_ERASEBKGND: {
        HDC hdc = (HDC)wParam;
        RECT rc;
        GetClientRect(hwnd, &rc);
        HBRUSH whiteBrush = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(hdc, &rc, whiteBrush);
        DeleteObject(whiteBrush);
        return TRUE;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        int gridX = 55, gridY = 70, slotW = 85, slotH = 30, cols = 6, gap = 4;
        int totalSlots = 96;

        SYSTEMTIME st;
        GetLocalTime(&st);

        // 绘制小时标签
        HFONT labelFont = CreateFontW(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        HFONT oldFont = (HFONT)SelectObject(hdc, labelFont);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(100, 100, 100));

        for (int h = 0; h < 16; h++) {
            int hour = 8 + h;
            if (hour >= 24) hour = hour - 24;
            WCHAR buf[8];
            swprintf(buf, 8, L"%02d时", hour);
            RECT hr = {5, gridY + h * (slotH + gap) - 2, 50, gridY + h * (slotH + gap) + slotH};
            DrawTextW(hdc, buf, -1, &hr, DT_RIGHT | DT_VCENTER);
        }
        SelectObject(hdc, oldFont);
        DeleteObject(labelFont);

        // 绘制时间格子
        for (int i = 0; i < totalSlots; i++) {
            int col = i % cols, row = i / cols;
            int x = gridX + col * (slotW + gap);
            int y = gridY + row * (slotH + gap);
            BOOL selected = (startAbs >= 0 && endAbs >= 0 && i >= std::min(startAbs,endAbs) && i <= std::max(startAbs,endAbs));

            int totalMin = 8 * 60 + i * 10;
            int slotHour = totalMin / 60;
            int slotMin = totalMin % 60;

            BOOL isDisabled = FALSE;
            if (slotHour < st.wHour || (slotHour == st.wHour && slotMin < st.wMinute)) {
                isDisabled = TRUE;
            }

            HRGN rgn = CreateRoundRectRgn(x, y, x + slotW, y + slotH, 6, 6);
            HBRUSH brush;
            if (isDisabled) {
                brush = CreateSolidBrush(RGB(230, 230, 230));
            } else if (selected) {
                brush = CreateSolidBrush(RGB(64, 158, 191));  // 选中蓝色
            } else {
                brush = CreateSolidBrush(RGB(245, 245, 245));
            }
            FillRgn(hdc, rgn, brush);

            // 边框
            HBRUSH borderBrush = CreateSolidBrush(selected ? RGB(50, 130, 160) : RGB(200, 200, 200));
            FrameRgn(hdc, rgn, borderBrush, 1, 1);
            DeleteObject(brush);
            DeleteObject(borderBrush);
            DeleteObject(rgn);

            WCHAR buf[32];
            swprintf(buf, 32, L":%02d", slotMin);
            SetBkMode(hdc, TRANSPARENT);
            if (isDisabled) {
                SetTextColor(hdc, RGB(180,180,180));
            } else if (selected) {
                SetTextColor(hdc, RGB(255,255,255));
            } else {
                SetTextColor(hdc, RGB(100,100,100));
            }
            RECT rc = {x, y, x + slotW, y + slotH};
            DrawTextW(hdc, buf, -1, &rc, DT_CENTER | DT_VCENTER);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        int x = LOWORD(lParam), y = HIWORD(lParam);
        int gridX = 55, gridY = 70, slotW = 85, slotH = 30, cols = 6, gap = 4;
        if (y >= gridY && y < gridY + 16 * (slotH + gap)) {
            int col = (x - gridX) / (slotW + gap);
            int row = (y - gridY) / (slotH + gap);
            if (col >= 0 && col < cols && row >= 0 && row < 16) {
                int slot = row * cols + col;

                SYSTEMTIME st;
                GetLocalTime(&st);
                int totalMin = 8 * 60 + slot * 10;
                int slotHour = totalMin / 60;
                int slotMin = totalMin % 60;

                if (slotHour < st.wHour || (slotHour == st.wHour && slotMin < st.wMinute)) {
                    MessageBeep(0);
                } else {
                    startAbs = slot;
                    endAbs = slot;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (wParam & MK_LBUTTON) {
            int x = LOWORD(lParam), y = HIWORD(lParam);
            int gridX = 55, gridY = 70, slotW = 85, slotH = 30, cols = 6, gap = 4;
            if (y >= gridY && y < gridY + 16 * (slotH + gap)) {
                int col = (x - gridX) / (slotW + gap);
                int row = (y - gridY) / (slotH + gap);
                if (col >= 0 && col < cols && row >= 0 && row < 16) {
                    int slot = row * cols + col;

                    SYSTEMTIME st;
                    GetLocalTime(&st);
                    int totalMin = 8 * 60 + slot * 10;
                    int slotHour = totalMin / 60;
                    int slotMin = totalMin % 60;

                    if (slotHour >= st.wHour && slot < 96) {
                        // 限制最大选择范围为12个格子（2小时）
                        int lo = std::min(startAbs, slot);
                        int hi = std::max(startAbs, slot);
                        if (hi - lo > 11) {
                            if (slot >= startAbs) {
                                slot = startAbs + 11;
                            } else {
                                slot = startAbs - 11;
                            }
                        }
                        endAbs = slot;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
            }
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (hStartTime && hEndTime && startAbs >= 0 && endAbs >= 0) {
            int lo = std::min(startAbs, endAbs);
            int hi = std::max(startAbs, endAbs);

            // 限制最大选择范围为12个格子（2小时）
            if (hi - lo > 11) {
                MessageBoxW(hwnd, L(19), L(26), MB_OK | MB_ICONWARNING);
                hi = lo + 11;
            }
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
void ShowEditBox(int id) {
    TimelineItem* item = FindItemById(id);
    if (!item) return;

    WCHAR buf[300];
    swprintf(buf, 300, L"%02d:%02d %s", item->hour, item->minute, item->text);

    int result = MessageBoxW(g_hwnd, L(24), L(25), MB_YESNOCANCEL);

    if (result == IDYES) {
        WCHAR input[300];
        wcscpy(input, buf);

        WCHAR* ctx;
        WCHAR* token = wcstok(input, L" \t", &ctx);
        if (token && wcslen(token) >= 5) {
            item->hour = _wtoi(token);
            item->minute = _wtoi(token + 3);
            token = wcstok(NULL, L"\0", &ctx);
            if (token) {
                while (*token == L' ' || *token == L'\t') token++;
                if (wcslen(token) > 0) {
                    wcsncpy(item->text, token, 255);
                    item->text[255] = 0;
                }
            }
        }
        InvalidateRect(g_hwnd, NULL, FALSE);
        SaveItems();
    } else if (result == IDNO) {
        DeleteItem(id);
        InvalidateRect(g_hwnd, NULL, FALSE);
        SaveItems();
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        SetTimer(hwnd, ID_TIMER, 50, NULL);
        // 初始滚动位置：让8:00显示在左侧
        RECT rc;
        GetClientRect(hwnd, &rc);
        g_scrollX = LEFT_MARGIN + LEFT_BLANK - 10;
        if (g_scrollX < 0) g_scrollX = 0;
        LoadItems();
        return 0;
    }

    case WM_WINDOWPOSCHANGED: {
        WINDOWPOS* wp = (WINDOWPOS*)lParam;
        if (!(wp->flags & SWP_NOSIZE)) {
            HRGN hRgn = CreateRoundRectRgn(0, 0, wp->cx, wp->cy, 20, 20);
            SetWindowRgn(hwnd, hRgn, TRUE);
            DeleteObject(hRgn);
        }
        return 0;
    }

    case WM_TIMER: {
        g_marqueePhase = (g_marqueePhase + 1) % 10;
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_ERASEBKGND: {
        HBRUSH bgBrush = CreateSolidBrush(RGB(253, 246, 227));
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect((HDC)wParam, &rc, bgBrush);
        DeleteObject(bgBrush);
        return 1;
    }

    case WM_GETMINMAXINFO: {
        MINMAXINFO* pMinMax = (MINMAXINFO*)lParam;
        int screenWidth = GetSystemMetrics(SM_CXSCREEN);
        pMinMax->ptMinTrackSize.x = screenWidth * 30 / 100;
        pMinMax->ptMaxTrackSize.x = screenWidth;
        pMinMax->ptMinTrackSize.y = 56;
        pMinMax->ptMaxTrackSize.y = 56;
        return 0;
    }

    case WM_NCHITTEST: {
        // Always return HTCLIENT so mouse messages reach the window proc
        return HTCLIENT;
    }

    case WM_SETCURSOR: {
        if (LOWORD(lParam) == HTLEFT || LOWORD(lParam) == HTRIGHT) {
            SetCursor(LoadCursor(NULL, IDC_SIZEWE));
            return TRUE;
        }
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        DrawTimeline(hdc, &rc);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        int x = LOWORD(lParam);
        int y = HIWORD(lParam);

        if (g_selectingRange) {
            g_selStartAbs = XToMinutes(x);
            g_selEndAbs = g_selStartAbs;
            SetCapture(hwnd);
            return 0;
        }

        if (g_locked) return 0;

        // Check if clicking on an item to drag it
        TimelineItem* item = g_items;
        g_draggingItem = 0;
        while (item) {
            int itemOffset = (item->hour - TIME_START_HOUR + 24) % 24 * 60 + item->minute;
            int ix = LEFT_MARGIN + LEFT_BLANK + itemOffset * GetMinWidth() - g_scrollX;
            int iy = 0;

            int endOffset = (item->endHour - TIME_START_HOUR + 24) % 24 * 60 + item->endMinute;
            int endX = LEFT_MARGIN + LEFT_BLANK + endOffset * GetMinWidth() - g_scrollX;
            int left = ix;
            int right = endX;
            if (right < left + 150) right = left + 150;

            if (x >= left && x <= right && y >= iy && y <= iy + ITEM_HEIGHT) {
                g_draggingItem = item->id;
                g_dragItemStartMinutes = (item->hour - TIME_START_HOUR + 24) % 24 * 60 + item->minute;
                g_startX = x;
                SetCapture(hwnd);
                return 0;
            }
            item = item->next;
        }

        // Otherwise, drag the timeline
        g_dragging = 1;
        g_startX = x;
        g_startScrollX = g_scrollX;
        SetCapture(hwnd);
        return 0;
    }

    case WM_MOUSEMOVE: {
        int x = LOWORD(lParam);

        if (g_selectingRange && g_selStartAbs != -1) {
            int newEndAbs = XToMinutes(x);
            // 限制最大选择范围为2小时
            int span = abs(newEndAbs - g_selStartAbs);
            if (span > 120) {
                if (newEndAbs > g_selStartAbs) {
                    newEndAbs = g_selStartAbs + 120;
                } else {
                    newEndAbs = g_selStartAbs - 120;
                }
            }
            g_selEndAbs = newEndAbs;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        // If dragging an item, update its time
        if (g_draggingItem) {
            TimelineItem* item = FindItemById(g_draggingItem);
            if (item) {
                int dx = x - g_startX;
                int newMinutes = g_dragItemStartMinutes + dx / GetMinWidth();
                if (newMinutes < 0) newMinutes = 0;
                int maxMinutes = (24 - TIME_START_HOUR) * 60 - 1;
                if (newMinutes > maxMinutes) newMinutes = maxMinutes;
                int newHour = TIME_START_HOUR + newMinutes / 60;
                if (newHour >= 24) newHour -= 24;
                int newMin = newMinutes % 60;

                // 计算原始条目的时长
                int origStart = item->hour * 60 + item->minute;
                int origEnd = item->endHour * 60 + item->endMinute;
                int duration = origEnd - origStart;
                if (duration <= 0) duration = 10;  // 默认10分钟

                int newEndHour = newHour;
                int newEndMin = newMin + duration;
                while (newEndMin >= 60) { newEndMin -= 60; newEndHour++; }
                if (newEndHour >= 24) newEndHour -= 24;

                // 检查是否与现有条目重叠
                if (!HasOverlap(newHour, newMin, newEndHour, newEndMin, item->id)) {
                    item->hour = newHour;
                    item->minute = newMin;
                    item->endHour = newEndHour;
                    item->endMinute = newEndMin;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            return 0;
        }

        // Otherwise, drag the timeline
        if (g_dragging) {
            g_scrollX = g_startScrollX - (x - g_startX);
            if (g_scrollX < 0) g_scrollX = 0;
            RECT rc;
            GetClientRect(hwnd, &rc);
            int endMinutes = (23 - TIME_START_HOUR) * 60 + 59;
            int maxScrollX = LEFT_MARGIN + LEFT_BLANK + endMinutes * GetMinWidth() + RIGHT_BLANK - rc.right;
            if (g_scrollX > maxScrollX) g_scrollX = maxScrollX;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        if (g_selectingRange) {
            ReleaseCapture();
            int nowAbs;
            SYSTEMTIME st;
            GetLocalTime(&st);
            nowAbs = st.wHour * 60 + st.wMinute;
            int maxAbs = 23 * 60 + 59;
            if (g_selStartAbs == -1 || g_selEndAbs == -1) {
                g_selectingRange = 0;
                return 0;
            }
            int s = g_selStartAbs < g_selEndAbs ? g_selStartAbs : g_selEndAbs;
            int e = g_selStartAbs > g_selEndAbs ? g_selStartAbs : g_selEndAbs;
            if (s <= nowAbs) {
                MessageBoxW(hwnd, L(21), L(26), MB_OK | MB_ICONWARNING);
                g_selectingRange = 0;
                return 0;
            }
            if (e > maxAbs) {
                MessageBoxW(hwnd, L(22), L(26), MB_OK | MB_ICONWARNING);
                g_selectingRange = 0;
                return 0;
            }
            if (e <= s) {
                MessageBoxW(hwnd, L(23), L(26), MB_OK | MB_ICONWARNING);
                g_selectingRange = 0;
                return 0;
            }
            // 限制最大时间段为2小时
            if (e - s > 120) {
                MessageBoxW(hwnd, L(19), L(26), MB_OK | MB_ICONWARNING);
                g_selectingRange = 0;
                return 0;
            }
            int sh = s / 60;
            int sm = s % 60;
            int eh = e / 60;
            int em = e % 60;

            // 检查是否与现有条目重叠
            if (HasOverlap(sh, sm, eh, em, -1)) {
                MessageBoxW(hwnd, L(20), L(26), MB_OK | MB_ICONWARNING);
                g_selectingRange = 0;
                g_selStartAbs = -1;
                g_selEndAbs = -1;
                g_pendingTextSel[0] = 0;
                return 0;
            }

            if (wcslen(g_pendingTextSel) == 0) wcscpy(g_pendingTextSel, L"(无标题)");
            AddItemWithEnd(sh, sm, g_pendingTextSel, eh, em);
            InvalidateRect(hwnd, NULL, FALSE);
            SaveItems();
            ScrollToMinutes((sh - TIME_START_HOUR) * 60 + sm);
            g_selectingRange = 0;
            g_selStartAbs = -1;
            g_selEndAbs = -1;
            g_pendingTextSel[0] = 0;
            return 0;
        }

        g_dragging = 0;
        g_draggingItem = 0;
        ReleaseCapture();
        SaveItems();
        return 0;
    }

    case WM_MOUSEWHEEL: {
        int delta = (short)HIWORD(wParam);
        if (wParam & MK_SHIFT) {
            // Shift+滚轮：缩放刻度
            int zoomDelta = (delta > 0) ? 10 : -10;
            int oldMinWidth = GetMinWidth();
            g_zoomLevel += zoomDelta;
            if (g_zoomLevel < 50) g_zoomLevel = 50;
            if (g_zoomLevel > 300) g_zoomLevel = 300;
            int newMinWidth = GetMinWidth();
            // 调整滚动位置以保持视点不变
            if (oldMinWidth != newMinWidth) {
                RECT rc;
                GetClientRect(hwnd, &rc);
                int centerX = rc.right / 2;
                int centerMinutes = (centerX + g_scrollX - LEFT_MARGIN - LEFT_BLANK) / oldMinWidth;
                g_scrollX = LEFT_MARGIN + LEFT_BLANK + centerMinutes * newMinWidth - centerX;
            }
        } else {
            g_scrollX += delta / 2;
            if (g_scrollX < 0) g_scrollX = 0;
            RECT rc;
            GetClientRect(hwnd, &rc);
            int endMinutes = (23 - TIME_START_HOUR) * 60 + 59;
            int maxScrollX = LEFT_MARGIN + LEFT_BLANK + endMinutes * GetMinWidth() + RIGHT_BLANK - rc.right;
            if (g_scrollX > maxScrollX) g_scrollX = maxScrollX;
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_CONTEXTMENU: {
        int x = LOWORD(lParam);
        int y = HIWORD(lParam);

        // 转换为客户坐标
        POINT pt = {x, y};
        ScreenToClient(hwnd, &pt);
        x = pt.x;
        y = pt.y;

        TimelineItem* item = g_items;
        int clickedId = -1;
        while (item) {
            int itemOffset = (item->hour - TIME_START_HOUR + 24) % 24 * 60 + item->minute;
            int ix = LEFT_MARGIN + LEFT_BLANK + itemOffset * GetMinWidth() - g_scrollX;
            int iy = 0;

            int endOffset = (item->endHour - TIME_START_HOUR + 24) % 24 * 60 + item->endMinute;
            int endX = LEFT_MARGIN + LEFT_BLANK + endOffset * GetMinWidth() - g_scrollX;
            int left = ix;
            int right = endX;
            if (right < left + 150) right = left + 150;

            if (x >= left && x <= right && y >= iy && y <= iy + ITEM_HEIGHT) {
                clickedId = item->id;
                break;
            }
            item = item->next;
        }

        HMENU hMenu = CreatePopupMenu();
        AppendMenuW(hMenu, MF_STRING, 1, L(0));  // 添加新条目
        if (clickedId != -1) {
            AppendMenuW(hMenu, MF_STRING, 3, L(1));  // 删除当前条目
        }
        AppendMenuW(hMenu, MF_STRING, 11, L(2));  // 删除所有条目
        AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
        AppendMenuW(hMenu, MF_STRING, 4, L(3));  // 滚动到当前时间
        AppendMenuW(hMenu, MF_STRING, 12, L(4));  // 恢复初始值
        AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
        AppendMenuW(hMenu, MF_STRING, 7, g_pinned ? L(5) : L(6));  // 取消置顶/置顶
        AppendMenuW(hMenu, MF_STRING, 8, L(7));  // 置屏幕顶部
        AppendMenuW(hMenu, MF_STRING, 9, L(8));  // 置屏幕底部
        AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
        AppendMenuW(hMenu, MF_STRING, 13, g_lang == 0 ? L(10) : L(11));  // 切换语言
        AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
        AppendMenuW(hMenu, MF_STRING, 5, L(9));  // 退出

        // 计算屏幕中心位置
        int screenW = GetSystemMetrics(SM_CXSCREEN);
        int screenH = GetSystemMetrics(SM_CYSCREEN);
        int menuW = 180;
        int menuH = 10 * GetSystemMetrics(SM_CYMENU);
        int centerX = (screenW - menuW) / 2;
        int centerY = (screenH - menuH) / 2;

        int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY,
            centerX, centerY, 0, hwnd, NULL);

        DestroyMenu(hMenu);

        if (cmd == 1) {
            ShowInputBox();
        } else if (cmd == 3) {
            if (clickedId != -1) {
                DeleteItem(clickedId);
                InvalidateRect(hwnd, NULL, FALSE);
                SaveItems();
            }
        } else if (cmd == 4) {
            SYSTEMTIME st;
            GetLocalTime(&st);
            int offset = (st.wHour - TIME_START_HOUR + 24) % 24 * 60 + st.wMinute;
            g_scrollX = LEFT_MARGIN + LEFT_BLANK + offset * GetMinWidth() - 300;
            if (g_scrollX < 0) g_scrollX = 0;
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (cmd == 12) {
            // 恢复初始值：重置缩放并滚动到当前时间
            g_zoomLevel = 100;
            SYSTEMTIME st;
            GetLocalTime(&st);
            int offset = (st.wHour - TIME_START_HOUR + 24) % 24 * 60 + st.wMinute;
            g_scrollX = LEFT_MARGIN + LEFT_BLANK + offset * GetMinWidth() - 300;
            if (g_scrollX < 0) g_scrollX = 0;
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (cmd == 11) {
            while (g_items) {
                TimelineItem* next = g_items->next;
                free(g_items);
                g_items = next;
            }
            InvalidateRect(hwnd, NULL, FALSE);
            SaveItems();
        } else if (cmd == 5) {
            PostMessage(hwnd, WM_CLOSE, 0, 0);
        } else if (cmd == 7) {
            g_pinned = !g_pinned;
            SetWindowPos(hwnd, g_pinned ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (cmd == 8) {
            RECT rc;
            GetWindowRect(hwnd, &rc);
            int screenHeight = GetSystemMetrics(SM_CYSCREEN);
            SetWindowPos(hwnd, HWND_TOP, rc.left, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOSIZE);
        } else if (cmd == 9) {
            RECT rc;
            GetWindowRect(hwnd, &rc);
            RECT workArea;
            SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0);
            int windowHeight = rc.bottom - rc.top;
            SetWindowPos(hwnd, HWND_TOP, rc.left, workArea.bottom - windowHeight, rc.right - rc.left, windowHeight, SWP_NOSIZE);
        } else if (cmd == 13) {
            // 切换语言
            g_lang = 1 - g_lang;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }

    case WM_KEYDOWN: {
        if (wParam == VK_SPACE || wParam == VK_RETURN) {
            ShowInputBox();
        } else if (wParam == VK_ESCAPE) {
            PostMessage(hwnd, WM_CLOSE, 0, 0);
        } else if (wParam == VK_LEFT) {
            if (GetKeyState(VK_SHIFT) & 0x8000) {
                // Shift+左箭头：缩小刻度
                if (g_zoomLevel > 50) {
                    g_zoomLevel -= 10;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else {
                g_scrollX -= HOUR_WIDTH / 2;
                if (g_scrollX < 0) g_scrollX = 0;
                InvalidateRect(hwnd, NULL, FALSE);
            }
        } else if (wParam == VK_RIGHT) {
            if (GetKeyState(VK_SHIFT) & 0x8000) {
                // Shift+右箭头：放大刻度
                if (g_zoomLevel < 300) {
                    g_zoomLevel += 10;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else {
                RECT rc;
                GetClientRect(hwnd, &rc);
                int endMinutes = (23 - TIME_START_HOUR) * 60 + 59;
                int maxScrollX = LEFT_MARGIN + LEFT_BLANK + endMinutes * GetMinWidth() + RIGHT_BLANK - rc.right;
                g_scrollX += HOUR_WIDTH / 2;
                if (g_scrollX > maxScrollX) g_scrollX = maxScrollX;
                InvalidateRect(hwnd, NULL, FALSE);
            }
        } else if (wParam == 0x41) {  // A键 - 向左滚动
            g_scrollX -= HOUR_WIDTH / 2;
            if (g_scrollX < 0) g_scrollX = 0;
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (wParam == 0x44) {  // D键 - 向右滚动
            RECT rc;
            GetClientRect(hwnd, &rc);
            int endMinutes = (23 - TIME_START_HOUR) * 60 + 59;
            int maxScrollX = LEFT_MARGIN + LEFT_BLANK + endMinutes * GetMinWidth() + RIGHT_BLANK - rc.right;
            g_scrollX += HOUR_WIDTH / 2;
            if (g_scrollX > maxScrollX) g_scrollX = maxScrollX;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }

    case WM_DESTROY: {
        KillTimer(hwnd, ID_TIMER);
        while (g_items) {
            TimelineItem* next = g_items->next;
            free(g_items);
            g_items = next;
        }
        PostQuitMessage(0);
        return 0;
    }

    default:
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPWSTR lpCmdLine, int nCmdShow) {
    srand((unsigned int)time(NULL));
    WNDCLASSEXW wc = {0};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(253, 246, 227));
    wc.lpszClassName = L"TimelineApp";
    wc.cbSize = sizeof(WNDCLASSEXW);

    if (!RegisterClassExW(&wc)) {
        MessageBoxW(NULL, L"Failed to register window class", L"Error", MB_ICONERROR);
        return 1;
    }

    int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    int defaultWidth = screenWidth;
    RECT workArea;
    SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0);
    int windowHeight = 56;

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"TimelineApp", L"Sundial",
        WS_POPUP | WS_VISIBLE,
        0, workArea.bottom - windowHeight, defaultWidth, windowHeight,
        NULL, NULL, hInstance, NULL);

    if (!hwnd) {
        MessageBoxW(NULL, L"Failed to create window", L"Error", MB_ICONERROR);
        return 1;
    }

    g_initialWidth = defaultWidth;
    HRGN hRgn = CreateRoundRectRgn(0, 0, defaultWidth, 56, 20, 20);
    SetWindowRgn(hwnd, hRgn, TRUE);
    DeleteObject(hRgn);

    g_hwnd = hwnd;

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return msg.wParam;
}
