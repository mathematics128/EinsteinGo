#include <iostream>
#include <string>
#include <vector>
#include <cstring>
#include <cstdint>
#include <ctime>
#include <chrono>
#include "../thirdparty/jsoncpp/json.h"
using namespace std;

// ================= EinStein würfelt nicht! 爱因斯坦棋裁判 =================
// 玩家 0：红方，左上出发，向右/下/右下移动，目标角 (4,4)。
// 玩家 1：蓝方，右下出发，向左/上/左上移动，目标角 (0,0)。
// 正数表示红方 1..6，负数表示蓝方 1..6，0 表示空格。
//
// Botzone 日志：
//   log[0]：裁判同时请求玩家 0、1 布局。
//   log[1]：双方同时返回布局。
//   log[2]：裁判请求红方第一步。
//   log[3]：红方走子；以后裁判/玩家输出交替出现。
//
// 布局 response：{"code":0..719}，或 {"layout":[六个不同的 1..6]}。
// 走子 response：{"x0":起点行,"y0":起点列,"x1":终点行,"y1":终点列}。
// 每一步使用的骰子保存在前一条裁判 request 中，重放时直接读取，不使用 initdata。

const int N = 5;
const int RED = 0;
const int BLUE = 1;
const int EMPTY = 0;

const int RED_REGION[6][2] = {
    { 0,0 },{ 0,1 },{ 0,2 },{ 1,0 },{ 1,1 },{ 2,0 }
};
const int BLUE_REGION[6][2] = {
    { 4,4 },{ 4,3 },{ 4,2 },{ 3,4 },{ 3,3 },{ 2,4 }
};

int board[N][N];

bool inBoard(int row, int col)
{
    return row >= 0 && row < N && col >= 0 && col < N;
}

int colorOf(int piece)
{
    if (piece > 0) return RED;
    if (piece < 0) return BLUE;
    return -1;
}

int numberOf(int piece)
{
    return piece >= 0 ? piece : -piece;
}

/* 学习一下对非法输入的边界处理 */

// 返回是否是合法字典序并将合法字典序解码至 permutation
bool decodeLayout(int code, int permutation[6])
{
    // 排除非法输入
    if (code < 0 || code >= 720) return false;
    const int factorial[6] = { 120, 24, 6, 2, 1, 1 };
    int available[6] = { 1, 2, 3, 4, 5, 6 };
    int count = 6;

    for (int index = 0; index < 6; ++index) {
        // 整除基数得到最高位的数字
        int selected = code / factorial[index];
        // 拿掉最高位的数字
        code %= factorial[index];
        // 排除非法输入
        if (selected < 0 || selected >= count) return false;
        // 填入位次对应的可行数
        permutation[index] = available[selected];
        // 删除已选择的元素
        for (int move = selected; move + 1 < count; ++move)
            available[move] = available[move + 1];
        --count;
    }
    return true;
}

// 将给定排列排列编码为字典序
int encodeLayout(const int permutation[6])
{
    // selected 为 perm[idx] 在剩余数字里的位次
    // 字典序算法为按位次编码：若顺序则结果为0，倒序结果最大
    const int factorial[6] = { 120, 24, 6, 2, 1, 1 };
    int available[6] = { 1, 2, 3, 4, 5, 6 };
    int count = 6;
    int code = 0;

    for (int index = 0; index < 6; ++index) {
        int selected = 0;
        // 逐个比对，直到找到可行的位置
        while (selected < count && available[selected] != permutation[index]) ++selected;
        // 排除非法输入
        if (selected == count) return -1;
        // 位次乘以基数
        code += selected * factorial[index];
        // 删除已选择的元素
        for (int move = selected; move + 1 < count; ++move)
            available[move] = available[move + 1];
        --count;
    }
    return code;
}

// 根据 permutation 与 color 将布局置于 board
void placeLayout(int color, const int permutation[6])
{
    const int (*region)[2] = color == RED ? RED_REGION : BLUE_REGION;
    int sign = color == RED ? 1 : -1;
    for (int index = 0; index < 6; ++index)
        board[region[index][0]][region[index][1]] = sign * permutation[index];
}

// 将输入 value 的两种可能格式：json obj & string 解析至 object 并返回解析是否成功
bool parseObject(const Json::Value& value, Json::Reader& reader, Json::Value& object)
{
    // 输入为 json obj 时直接读入
    if (value.isObject()) {
        object = value;
        return true;
    }
    // 输入为 string 时尝试解析并返回是否成功
    if (value.isString() && reader.parse(value.asString(), object))
        return object.isObject();
    return false;
}

// 将 frame[playerKey]["response"/"content"] 解析至 response 并返回解析是否成功
bool readResponse(const Json::Value& frame, const string& playerKey,
    Json::Reader& reader, Json::Value& response)
{
    if (!frame.isObject() || !frame[playerKey].isObject()) return false;
    const Json::Value& player = frame[playerKey];
    // frame[playerKey] 内容的键可以为 "response" 或 "content"
    if (player.isMember("response"))
        return parseObject(player["response"], reader, response);
    if (player.isMember("content"))
        return parseObject(player["content"], reader, response);
    return false;
}

// 将 frame[playerKey]["response"/"content"]["code"/"layout"] 解码为 permutation
bool readLayout(const Json::Value& frame, const string& playerKey,
    Json::Reader& reader, int permutation[6])
{
    Json::Value response;
    if (!readResponse(frame, playerKey, reader, response)) return false;

    // 解码as字典序
    if (response["code"].isInt() || response["code"].isUInt())
        return decodeLayout(response["code"].asInt(), permutation);

    // 解码as布局
    const Json::Value& layout = response["layout"];
    // 必须为长为6的数组
    if (!layout.isArray() || layout.size() != 6) return false;
    bool used[7] = { false, false, false, false, false, false, false };
    for (int index = 0; index < 6; ++index) {
        // 每一位都是整数
        if (!layout[index].isInt()) return false;
        int number = layout[index].asInt();
        // 且在1到6，且没有使用过
        if (number < 1 || number > 6 || used[number]) return false;
        used[number] = true;
        permutation[index] = number;
    }
    return true;
}

// 遍历找到 color 方 number 字的坐标并读入 row,col ，并返回是否成功找到
bool findPiece(int color, int number, int& row, int& col)
{
    for (int currentRow = 0; currentRow < N; ++currentRow)
        for (int currentCol = 0; currentCol < N; ++currentCol) {
            int piece = board[currentRow][currentCol];
            if (piece != EMPTY && colorOf(piece) == color && numberOf(piece) == number) {
                row = currentRow;
                col = currentCol;
                return true;
            }
        }
    return false;
}

// 返回摇到 dice 时 color 可走的所有子作为 vector
vector<int> allowedNumbers(int color, int dice)
{
    vector<int> result;
    int row, col;
    // 存在该子则只能走该子
    if (findPiece(color, dice, row, col)) {
        result.push_back(dice);
        return result;
    }

    // 不存在则向下找
    for (int number = dice - 1; number >= 1; --number)
        if (findPiece(color, number, row, col)) {
            result.push_back(number);
            break;
        }
    // 向上找
    for (int number = dice + 1; number <= 6; ++number)
        if (findPiece(color, number, row, col)) {
            result.push_back(number);
            break;
        }
    return result;
}

// 返回 number 子是否可走
bool numberAllowed(int color, int dice, int number)
{
    vector<int> allowed = allowedNumbers(color, dice);
    for (size_t index = 0; index < allowed.size(); ++index)
        if (allowed[index] == number) return true;
    return false;
}

// 判断并返回是否合法着法并在合法时走子（改变 board 布局）
bool applyMove(int color, int dice, int x0, int y0, int x1, int y1)
{
    // 在棋盘内
    if (!inBoard(x0, y0) || !inBoard(x1, y1)) return false;
    int piece = board[x0][y0];
    // 是己方子
    if (piece == EMPTY || colorOf(piece) != color) return false;
    // 根据骰子结果允许走
    if (!numberAllowed(color, dice, numberOf(piece))) return false;

    int rowStep = x1 - x0;
    int colStep = y1 - y0;
    bool validDirection;
    // 红方可向右下走
    if (color == RED)
        validDirection = (rowStep == 0 && colStep == 1) ||
        (rowStep == 1 && colStep == 0) ||
        (rowStep == 1 && colStep == 1);
    // 蓝方可向左上走
    else
        validDirection = (rowStep == 0 && colStep == -1) ||
        (rowStep == -1 && colStep == 0) ||
        (rowStep == -1 && colStep == -1);
    if (!validDirection) return false;

    // 原位变成空
    board[x0][y0] = EMPTY;
    // 目标位无条件被替换
    board[x1][y1] = piece; // 目标上的敌方或己方棋子均被吃掉。
    return true;
}

// 返回 color 方剩余子数
int countPieces(int color)
{
    int count = 0;
    for (int row = 0; row < N; ++row)
        for (int col = 0; col < N; ++col)
            if (board[row][col] != EMPTY && colorOf(board[row][col]) == color)
                ++count;
    return count;
}

// 返回 color 方是否获胜
bool hasWon(int color)
{
    // 红方走到右下
    if (color == RED && board[N - 1][N - 1] > 0) return true;
    // 蓝方走到左上
    if (color == BLUE && board[0][0] < 0) return true;
    // 对方无子力
    return countPieces(color == RED ? BLUE : RED) == 0;
}

// 丢骰子（手搓的伪随机数生成器）
int rollDice()
{
    uint64_t value = (uint64_t)chrono::high_resolution_clock::now().time_since_epoch().count();
    value ^= (uint64_t)clock() << 32;
    value ^= (uint64_t)(uintptr_t)&value;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
    value ^= value >> 31;
    return (int)(value % 6) + 1;
}

// 从 judgeFrame 中读取骰子点数并返回（若不合法则返回0）
int readDice(const Json::Value& judgeFrame, const string& playerKey)
{
    // 为什么这里直接假定 judgeFrame 的结构了？
    const Json::Value& dice = judgeFrame["output"]["content"][playerKey]["dice"];
    if (!dice.isInt()) return 0;
    int value = dice.asInt();
    return value >= 1 && value <= 6 ? value : 0;
}

// 把当前 board 局面写入 json value 对象 request
void writeBoard(Json::Value& request)
{
    for (int row = 0; row < N; ++row)
        for (int col = 0; col < N; ++col)
            request["board"][row][col] = board[row][col];
}

// 改变 content[playerKey] 使之变为对 color 的布局请求
void writeLayoutRequest(Json::Value& content, const string& playerKey, int color)
{
    Json::Value& request = content[playerKey];
    request["phase"] = "layout";
    request["color"] = color;
    const int (*region)[2] = color == RED ? RED_REGION : BLUE_REGION;
    for (int index = 0; index < 6; ++index) {
        request["region"][index][0] = region[index][0];
        request["region"][index][1] = region[index][1];
    }
}

// 改变 content[playerKey] 使之变为对 color 的走子请求
void writeMoveRequest(Json::Value& content, int color, int dice,
    int redCode, int blueCode,
    int lastX0, int lastY0, int lastX1, int lastY1)
{
    string playerKey = color == RED ? "0" : "1";
    Json::Value& request = content[playerKey];
    request["phase"] = "move";
    request["color"] = color;
    request["dice"] = dice;
    request["red_code"] = redCode;
    request["blue_code"] = blueCode;
    request["opp_code"] = color == RED ? blueCode : redCode;
    request["lastx0"] = lastX0;
    request["lasty0"] = lastY0;
    request["lastx1"] = lastX1;
    request["lasty1"] = lastY1;
    writeBoard(request);
}

// 将初始布局与可行域写入 json value 对象 display
void writeInitialDisplay(Json::Value& display,
    const int redLayout[6], const int blueLayout[6])
{
    display["action"] = "INIT";
    for (int index = 0; index < 6; ++index) {
        display["red_layout"][index] = redLayout[index];
        display["blue_layout"][index] = blueLayout[index];
        display["red_region"][index][0] = RED_REGION[index][0];
        display["red_region"][index][1] = RED_REGION[index][1];
        display["blue_region"][index][0] = BLUE_REGION[index][0];
        display["blue_region"][index][1] = BLUE_REGION[index][1];
    }
}

// 将游戏非正常结束原因与胜方写入 json value 对象 output
void finishInvalid(Json::Value& output, int loser, const string& error)
{
    int winner = loser == RED ? BLUE : RED;
    output["command"] = "finish";
    output["display"]["err"] = error;
    output["display"]["winner"] = winner;
    output["content"][loser == RED ? "0" : "1"] = 0;
    output["content"][winner == RED ? "0" : "1"] = 2;
}

Json::Value judgeProcess(const Json::Value& input)
{
    // 解析输入对象并判断是否成功及日志是否为数组
    Json::Reader reader;
    Json::Value output;
    if (!input.isObject() || !input["log"].isArray()) {
        output["command"] = "error";
        output["error"] = "invalid input";
        return output;
    }
    const Json::Value& logs = input["log"];

    // 初始化棋盘
    memset(board, 0, sizeof(board));

    // 日志为空时发送初始布局请求并返回
    if (logs.size() == 0) {
        output["command"] = "request";
        output["display"]["action"] = "WAIT_LAYOUT";
        writeLayoutRequest(output["content"], "0", RED);
        writeLayoutRequest(output["content"], "1", BLUE);
        return output;
    }

    // 读入双方初始布局
    int redLayout[6], blueLayout[6];
    bool redValid = logs.size() > 1 && readLayout(logs[1], "0", reader, redLayout);
    bool blueValid = logs.size() > 1 && readLayout(logs[1], "1", reader, blueLayout);
    if (!redValid || !blueValid) {
        // 双方非法时平局
        if (!redValid && !blueValid) {
            output["command"] = "finish";
            output["display"]["err"] = "INVALIDLAYOUT";
            output["display"]["winner"] = 2;
            output["content"]["0"] = 0;
            output["content"]["1"] = 0;
        }
        // 一方非法时对方获胜
        else {
            finishInvalid(output, redValid ? BLUE : RED, "INVALIDLAYOUT");
        }
        return output;
    }

    // 双方合法时做布局
    placeLayout(RED, redLayout);
    placeLayout(BLUE, blueLayout);
    int redCode = encodeLayout(redLayout);
    int blueCode = encodeLayout(blueLayout);

    // 双方完成初始布局时向 RED 发送走子请求
    if (logs.size() == 2) {
        output["command"] = "request";
        writeInitialDisplay(output["display"], redLayout, blueLayout);
        writeBoard(output["display"]);
        writeMoveRequest(output["content"], RED, rollDice(), redCode, blueCode,
            -1, -1, -1, -1);
        return output;
    }

    // 逐步读入走子输入并模拟
    int moveIndex = 0;
    for (int logIndex = 3; logIndex < (int)logs.size(); logIndex += 2, ++moveIndex) {
        int color = moveIndex % 2 == 0 ? RED : BLUE;
        string playerKey = color == RED ? "0" : "1";
        bool latest = logIndex == (int)logs.size() - 1;
        int dice = readDice(logs[logIndex - 1], playerKey);

        Json::Value response;
        bool parsed = dice != 0 && readResponse(logs[logIndex], playerKey, reader, response) &&
            response["x0"].isInt() && response["y0"].isInt() &&
            response["x1"].isInt() && response["y1"].isInt();
        // 若输入非法，为最后一步则输出错误并返回，不为最后一步则返回错误帧
        if (!parsed) {
            if (latest) {
                string verdict = logs[logIndex][playerKey]["verdict"].asString();
                finishInvalid(output, color,
                    verdict.empty() || verdict == "OK"
                    ? "INVALID_INPUT" : "INVALID_INPUT_VERDICT_" + verdict);
                return output;
            }
            output["command"] = "error";
            output["error"] = "corrupted log";
            return output;
        }

        int x0 = response["x0"].asInt();
        int y0 = response["y0"].asInt();
        int x1 = response["x1"].asInt();
        int y1 = response["y1"].asInt();
        // 尝试走子，失败时输出错误并返回
        if (!applyMove(color, dice, x0, y0, x1, y1)) {
            if (latest) {
                finishInvalid(output, color, "INVALIDMOVE");
                return output;
            }
            output["command"] = "error";
            output["error"] = "corrupted log";
            return output;
        }

        // 持续走子至最后一步
        if (!latest) continue;

        // 输出局面至 display
        output["display"]["x0"] = x0;
        output["display"]["y0"] = y0;
        output["display"]["x1"] = x1;
        output["display"]["y1"] = y1;
        output["display"]["dice"] = dice;
        output["display"]["color"] = color;
        output["display"]["turn"] = moveIndex;
        writeBoard(output["display"]);

        // 若走完这一步获胜则发出结束命令
        if (hasWon(color)) {
            int loser = color == RED ? BLUE : RED;
            output["command"] = "finish";
            output["display"]["winner"] = color;
            output["content"][color == RED ? "0" : "1"] = 2;
            output["content"][loser == RED ? "0" : "1"] = 0;
        }
        // 否则发出走下一步请求
        else {
            int nextColor = color == RED ? BLUE : RED;
            output["command"] = "request";
            writeMoveRequest(output["content"], nextColor, rollDice(), redCode, blueCode,
                x0, y0, x1, y1);
        }

        // 已经完成所有可能情况的处理，返回
        return output;
    }

    // 日志长度不是“布局请求 + 成对的请求/响应”时无法推进
    output["command"] = "error";
    output["error"] = "corrupted log length";
    return output;
}

/*
裁判程序与玩家程序之间可能还有一个负责数据处理与转发的程序，也可以同时作为UI程序。
这个可能才是编程作业的主要部分。
*/
