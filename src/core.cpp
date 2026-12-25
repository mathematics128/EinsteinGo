#include "core.h"
#include "embedded.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace {

// 将 UTF-8 字符串转换为宽字符（UTF-16）字符串
std::wstring utf8ToWide(const std::string& text)
{
    if (text.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring wide((size_t)len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), &wide[0], len);
    return wide;
}

// 将宽字符（UTF-16）字符串转换为 UTF-8 字符串
std::string wideToUtf8(const std::wstring& wide)
{
    if (wide.empty()) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return std::string();
    std::string text((size_t)len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), &text[0], len, nullptr, nullptr);
    return text;
}

// 由 UTF-8 字符串构造文件系统路径对象
std::filesystem::path pathFromUtf8(const std::string& text)
{
    return std::filesystem::path(utf8ToWide(text));
}

// 将文件系统路径对象转换为 UTF-8 字符串
std::string pathToUtf8(const std::filesystem::path& path)
{
    return wideToUtf8(path.wstring());
}

// 生成“年-月-日 时:分:秒”格式的当前本地时间字符串
std::string currentTimeString()
{
    std::time_t now = std::time(nullptr);
    std::tm local;
    localtime_s(&local, &now);
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &local);
    return std::string(buffer);
}

// 生成用于文件名的紧凑时间戳字符串（年月日-时分秒）
std::string timestampFileString()
{
    std::time_t now = std::time(nullptr);
    std::tm local;
    localtime_s(&local, &now);
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y%m%d-%H%M%S", &local);
    return std::string(buffer);
}

// 校验并解析 JSON 棋盘数组，写入 5×5 的 int8 棋盘
bool parseBoardArray(const Json::Value& source, int8_t out[rules::N][rules::N])
{
    if (!source.isArray() || source.size() != (Json::ArrayIndex)rules::N) return false;
    for (int row = 0; row < rules::N; ++row) {
        if (!source[row].isArray() || source[row].size() != (Json::ArrayIndex)rules::N) return false;
        for (int col = 0; col < rules::N; ++col) {
            if (!source[row][col].isIntegral()) return false;
            int value = source[row][col].asInt();
            if (value < -6 || value > 6) return false;
            out[row][col] = (int8_t)value;
        }
    }
    return true;
}

// 判断裁判帧是否为布局请求
bool isLayoutRequest(const Json::Value& frame)
{
    if (!frame.isObject()) return false;
    const Json::Value& display = frame["display"];
    if (display.isObject() && display["action"].isString() &&
        display["action"].asString() == "WAIT_LAYOUT")
        return true;
    const Json::Value& content = frame["content"];
    if (content.isObject()) {
        if (content["0"].isObject() && content["0"]["phase"].isString() &&
            content["0"]["phase"].asString() == "layout") return true;
        if (content["1"].isObject() && content["1"]["phase"].isString() &&
            content["1"]["phase"].asString() == "layout") return true;
    }
    return false;
}

// 从裁判请求帧中解析当前行动方颜色（0 红、1 蓝），无法判断时返回 -1
int requestColorOfFrame(const Json::Value& frame)
{
    if (!frame.isObject()) return -1;
    const Json::Value& content = frame["content"];
    if (!content.isObject()) return -1;
    bool has0 = content.isMember("0");
    bool has1 = content.isMember("1");
    if (has0 == has1) return -1;
    const Json::Value& request = content[has0 ? "0" : "1"];
    if (!request.isObject()) return -1;
    if (request["color"].isInt()) {
        int color = request["color"].asInt();
        if (color == 0 || color == 1) return color;
    }
    return has0 ? 0 : 1;
}

// 校验布局响应（code 或 layout 数组）并统一规范化为只含 code 的形式
bool normalizeLayoutResponse(const Json::Value& response, Json::Value& normalized, std::string& err)
{
    if (!response.isObject()) {
        err = "布局响应不是对象";
        return false;
    }
    const Json::Value& body = (response.isMember("response") && response["response"].isObject())
        ? response["response"] : response;
    int code = -1;
    if (body["code"].isIntegral()) {
        code = body["code"].asInt();
        int permutation[6];
        if (!rules::decodeLayout(code, permutation)) {
            err = "布局编码无效";
            return false;
        }
    } else if (body["layout"].isArray() && body["layout"].size() == 6) {
        int permutation[6];
        bool used[7] = { false, false, false, false, false, false, false };
        for (int i = 0; i < 6; ++i) {
            if (!body["layout"][i].isIntegral()) {
                err = "布局数组格式无效";
                return false;
            }
            int v = body["layout"][i].asInt();
            if (v < 1 || v > 6 || used[v]) {
                err = "布局数组不是 1..6 的排列";
                return false;
            }
            used[v] = true;
            permutation[i] = v;
        }
        code = rules::encodeLayout(permutation);
        if (code < 0) {
            err = "布局编码失败";
            return false;
        }
    } else {
        err = "布局响应缺少 code 或 layout";
        return false;
    }
    normalized = Json::Value(Json::objectValue);
    normalized["code"] = code;
    return true;
}

} // namespace

// 构造快照对象，棋盘全部清零
GameEngine::Snapshot::Snapshot()
{
    std::memset(board, 0, sizeof(board));
}

// 构造引擎对象，初始化 log 与双方布局响应
GameEngine::GameEngine()
{
    log = Json::Value(Json::arrayValue);
    layoutResp[0] = Json::Value(Json::objectValue);
    layoutResp[1] = Json::Value(Json::objectValue);
}

// 由 log 长度统计当前已走的步数
int GameEngine::movesPlayed() const
{
    if (log.size() < 3) return 0;
    return (int)((log.size() - 3) / 2);
}

// 把 log 交给裁判重放，返回新的裁判帧（失败时写入 err）
Json::Value GameEngine::callJudge(std::string& err) const
{
    Json::Value input(Json::objectValue);
    input["log"] = log;
    Json::Value frame = runJudge(input);
    if (!frame.isObject() || !frame["command"].isString()) {
        err = "裁判返回格式异常";
        return Json::Value(Json::nullValue);
    }
    if (frame["command"].asString() == "error") {
        err = frame["error"].isString() ? frame["error"].asString() : "裁判错误";
        return Json::Value(Json::nullValue);
    }
    return frame;
}

// 按难度与布局选项调用机器人，返回其响应（失败时写入 err）
Json::Value GameEngine::callBot(int color, const Json::Value& request, std::string& err)
{
    Json::Value input(Json::objectValue);
    input["request"] = request;
    Json::Value options(Json::objectValue);
    options["level"] = cfg.players[color].level;
    if (request.isObject() && request["phase"].isString() && request["phase"].asString() == "layout")
        options["layout"] = cfg.botRandomLayout ? "random" : "fixed";
    input["options"] = options;

    Json::Value output = runBot(input);
    if (!output.isObject() || !output.isMember("response") || !output["response"].isObject()) {
        err = output.isObject() && output["error"].isString() ? output["error"].asString() : "机器人返回异常";
        return Json::Value(Json::nullValue);
    }
    if (output.isMember("error") && output["error"].isString()) {
        err = output["error"].asString();
        return Json::Value(Json::nullValue);
    }
    return output["response"];
}

// 把对局标记为电脑异常结束，并判另一方获胜
void GameEngine::markComputerAbnormal(int loserColor, const std::string& reason)
{
    phase = Phase::Finished;
    computerAbnormal_ = true;
    winner_ = loserColor == rules::RED ? rules::BLUE : rules::RED;
    finishErr_ = reason.empty() ? "电脑异常" : reason;
}

// 用给定配置重置状态并开始新对局，然后推进到第一个待处理状态
bool GameEngine::startNewGame(const GameConfig& newConfig, std::string& err)
{
    err.clear();
    cfg = newConfig;
    log = Json::Value(Json::arrayValue);
    phase = Phase::Idle;
    layoutSubmitted[0] = layoutSubmitted[1] = false;
    layoutResp[0] = Json::Value(Json::objectValue);
    layoutResp[1] = Json::Value(Json::objectValue);
    winner_ = -1;
    computerAbnormal_ = false;
    finishErr_.clear();
    return advance(err);
}

// 循环推进对局，直到需要人类操作或对局结束
bool GameEngine::advance(std::string& err)
{
    err.clear();
    while (true) {
        if (log.size() == 0 || log.size() % 2 == 0) {
            Json::Value frame = callJudge(err);
            if (frame.isNull()) return false;
            Json::Value entry(Json::objectValue);
            entry["output"] = frame;
            log.append(entry);
        }

        const Json::Value& frame = log[(Json::ArrayIndex)(log.size() - 1)]["output"];
        std::string command = frame["command"].isString() ? frame["command"].asString() : "";
        if (command == "finish") {
            phase = Phase::Finished;
            const Json::Value& display = frame["display"];
            winner_ = display["winner"].isInt() ? display["winner"].asInt() : 2;
            computerAbnormal_ = false;
            finishErr_.clear();
            if (display["err"].isString() && !display["err"].asString().empty())
                finishErr_ = display["err"].asString();
            return true;
        }
        if (command != "request") {
            err = "未知裁判指令";
            return false;
        }

        if (isLayoutRequest(frame)) {
            for (int color = 0; color < 2; ++color) {
                if (layoutSubmitted[color]) continue;
                if (cfg.players[color].type != PlayerType::Bot) continue;
                std::string berr;
                const std::string key = color == 0 ? "0" : "1";
                Json::Value response = callBot(color, frame["content"][key], berr);
                Json::Value normalized;
                if (response.isNull() || !normalizeLayoutResponse(response, normalized, berr)) {
                    markComputerAbnormal(color, berr);
                    return true;
                }
                layoutResp[color] = normalized;
                layoutSubmitted[color] = true;
            }
            int waitingColor = -1;
            for (int color = 0; color < 2; ++color) {
                if (!layoutSubmitted[color] && cfg.players[color].type == PlayerType::Human) {
                    waitingColor = color;
                    break;
                }
            }
            if (waitingColor >= 0) {
                phase = Phase::Layout;
                return true;
            }
            Json::Value responseFrame(Json::objectValue);
            for (int color = 0; color < 2; ++color)
                responseFrame[color == 0 ? "0" : "1"]["response"] = layoutResp[color];
            log.append(responseFrame);
            continue;
        }

        int color = requestColorOfFrame(frame);
        if (color < 0) {
            err = "裁判请求缺少玩家";
            return false;
        }
        const std::string key = color == 0 ? "0" : "1";
        const Json::Value& request = frame["content"][key];

        if (cfg.players[color].type == PlayerType::Bot) {
            std::string berr;
            Json::Value response = callBot(color, request, berr);
            int8_t board[rules::N][rules::N];
            std::memset(board, 0, sizeof(board));
            int dice = request["dice"].isInt() ? request["dice"].asInt() : 0;
            int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            bool ok = !response.isNull() &&
                parseBoardArray(request["board"], board) &&
                response["x0"].isIntegral() && response["y0"].isIntegral() &&
                response["x1"].isIntegral() && response["y1"].isIntegral();
            if (ok) {
                x0 = response["x0"].asInt();
                y0 = response["y0"].asInt();
                x1 = response["x1"].asInt();
                y1 = response["y1"].asInt();
                ok = rules::isLegalMove(board, color, dice, x0, y0, x1, y1);
                if (!ok && berr.empty()) berr = "机器人返回非法着法";
            } else if (berr.empty()) {
                berr = "机器人返回格式错误";
            }
            if (!ok) {
                markComputerAbnormal(color, berr);
                return true;
            }
            Json::Value responseFrame(Json::objectValue);
            Json::Value& body = responseFrame[key]["response"];
            body["x0"] = x0;
            body["y0"] = y0;
            body["x1"] = x1;
            body["y1"] = y1;
            log.append(responseFrame);
            continue;
        }

        phase = Phase::Moving;
        return true;
    }
}

// 提交人类玩家的布局编码并继续推进对局
bool GameEngine::submitHumanLayout(int color, int code, std::string& err)
{
    err.clear();
    if (phase != Phase::Layout) {
        err = "当前不是布局阶段";
        return false;
    }
    if (color != 0 && color != 1) {
        err = "颜色非法";
        return false;
    }
    if (cfg.players[color].type != PlayerType::Human) {
        err = "该方由电脑布局";
        return false;
    }
    if (layoutSubmitted[color]) {
        err = "该方已提交布局";
        return false;
    }
    int waiting = -1;
    for (int c = 0; c < 2; ++c) {
        if (!layoutSubmitted[c] && cfg.players[c].type == PlayerType::Human) {
            waiting = c;
            break;
        }
    }
    if (color != waiting) {
        err = "现在轮到另一方布局";
        return false;
    }
    int permutation[6];
    if (!rules::decodeLayout(code, permutation)) {
        err = "布局编码无效";
        return false;
    }
    Json::Value normalized(Json::objectValue);
    normalized["code"] = code;
    layoutResp[color] = normalized;
    layoutSubmitted[color] = true;
    return advance(err);
}

// 校验并提交人类玩家的着法，然后继续推进对局
bool GameEngine::submitHumanMove(int color, const rules::Move& mv, std::string& err)
{
    err.clear();
    if (phase != Phase::Moving) {
        err = "当前不能走子";
        return false;
    }
    if (color != 0 && color != 1) {
        err = "颜色非法";
        return false;
    }
    if (cfg.players[color].type != PlayerType::Human) {
        err = "当前不是人类回合";
        return false;
    }
    if (log.size() < 3 || log.size() % 2 == 0) {
        err = "内部状态错误";
        return false;
    }
    const Json::Value& frame = log[(Json::ArrayIndex)(log.size() - 1)]["output"];
    if (requestColorOfFrame(frame) != color) {
        err = "还没轮到你走子";
        return false;
    }
    const std::string key = color == 0 ? "0" : "1";
    const Json::Value& request = frame["content"][key];
    int8_t board[rules::N][rules::N];
    std::memset(board, 0, sizeof(board));
    int dice = request["dice"].isInt() ? request["dice"].asInt() : 0;
    if (!parseBoardArray(request["board"], board) || dice < 1 || dice > 6) {
        err = "局面数据异常";
        return false;
    }
    if (!rules::isLegalMove(board, color, dice, mv.x0, mv.y0, mv.x1, mv.y1)) {
        err = "非法着法";
        return false;
    }
    Json::Value responseFrame(Json::objectValue);
    Json::Value& body = responseFrame[key]["response"];
    body["x0"] = mv.x0;
    body["y0"] = mv.y0;
    body["x1"] = mv.x1;
    body["y1"] = mv.y1;
    log.append(responseFrame);
    return advance(err);
}

// 截断 log 回退到上一次轮到人类的回合（悔棋）
bool GameEngine::undo(std::string& err)
{
    err.clear();
    if (phase != Phase::Moving) {
        err = "当前不能悔棋";
        return false;
    }
    if (log.size() < 3 || log.size() % 2 == 0) {
        err = "内部状态错误";
        return false;
    }
    int currentColor = requestColorOfFrame(log[(Json::ArrayIndex)(log.size() - 1)]["output"]);
    if (currentColor < 0 || cfg.players[currentColor].type != PlayerType::Human) {
        err = "只能在自己的回合悔棋";
        return false;
    }

    size_t keep = 0;
    if (!cfg.pve) {
        if (log.size() < 5) {
            err = "还没有可悔的棋步";
            return false;
        }
        keep = log.size() - 2;
    } else {
        size_t index = log.size() - 1;
        if (index < 6) {
            err = "还没有可悔的棋步";
            return false;
        }
        size_t prevIndex = index - 4;
        const Json::Value& prevFrame = log[(Json::ArrayIndex)prevIndex]["output"];
        if (prevIndex < 2 || !prevFrame.isObject() || requestColorOfFrame(prevFrame) != currentColor) {
            err = "还没有可悔的棋步";
            return false;
        }
        keep = prevIndex + 1;
    }

    Json::Value newLog(Json::arrayValue);
    for (size_t i = 0; i < keep; ++i) newLog.append(log[(Json::ArrayIndex)i]);
    log = newLog;
    phase = Phase::Moving;
    winner_ = -1;
    computerAbnormal_ = false;
    finishErr_.clear();
    return true;
}

// 由 log 派生界面显示所需的当前对局快照
GameEngine::Snapshot GameEngine::snapshot() const
{
    Snapshot s;
    s.phase = phase;
    s.winner = winner_;
    s.finishReason.clear();

    if (phase == Phase::Idle) {
        s.statusText = "未开始对局";
        return s;
    }

    if (phase == Phase::Layout) {
        s.waitingLayout = true;
        int waiting = -1;
        for (int c = 0; c < 2; ++c) {
            if (!layoutSubmitted[c] && cfg.players[c].type == PlayerType::Human) {
                waiting = c;
                break;
            }
        }
        s.layoutColor = waiting;
        s.statusText = waiting == 0 ? "红方布置初始布局" : "蓝方布置初始布局";
        return s;
    }

    if (phase == Phase::Moving) {
        if (log.size() >= 3 && log.size() % 2 == 1) {
            const Json::Value& frame = log[(Json::ArrayIndex)(log.size() - 1)]["output"];
            int color = requestColorOfFrame(frame);
            if (color >= 0) {
                const std::string key = color == 0 ? "0" : "1";
                const Json::Value& request = frame["content"][key];
                if (parseBoardArray(request["board"], s.board)) {
                    s.turnColor = color;
                    s.dice = request["dice"].isInt() ? request["dice"].asInt() : 0;
                    if (s.dice >= 1 && s.dice <= 6)
                        s.allowedNumbers = rules::allowedNumbers(s.board, color, s.dice);
                }
            }
            const Json::Value& display = frame["display"];
            if (display.isObject() &&
                display["x0"].isInt() && display["y0"].isInt() &&
                display["x1"].isInt() && display["y1"].isInt()) {
                s.hasLastMove = true;
                s.lastMove = rules::Move{ display["x0"].asInt(), display["y0"].asInt(),
                                          display["x1"].asInt(), display["y1"].asInt() };
            }
            if (s.turnColor >= 0) {
                const char* side = s.turnColor == 0 ? "红方" : "蓝方";
                s.statusText = std::string(side) +
                    (cfg.players[s.turnColor].type == PlayerType::Bot ? "（电脑）" : "（玩家）") + "回合";
                if (s.dice > 0) s.statusText += "，骰子 " + std::to_string(s.dice);
                if (cfg.players[s.turnColor].type == PlayerType::Human) {
                    if (!cfg.pve) {
                        if (log.size() >= 5) s.canUndo = true;
                    } else {
                        size_t index = log.size() - 1;
                        if (index >= 6) {
                            const Json::Value& prev = log[(Json::ArrayIndex)(index - 4)]["output"];
                            if (requestColorOfFrame(prev) == s.turnColor) s.canUndo = true;
                        }
                    }
                }
            } else {
                s.statusText = "等待继续";
            }
        } else {
            s.statusText = "等待继续";
        }
        return s;
    }

    // Finished
    s.turnColor = -1;
    const Json::Value* lastFrame = nullptr;
    if (log.size() >= 1 && log.size() % 2 == 1) {
        const Json::Value& f = log[(Json::ArrayIndex)(log.size() - 1)]["output"];
        if (f.isObject()) lastFrame = &f;
    }

    bool boardSet = false;
    std::string judgeErr;
    if (lastFrame) {
        const Json::Value& display = (*lastFrame)["display"];
        if (display.isObject()) {
            if (parseBoardArray(display["board"], s.board)) boardSet = true;
            if (display["err"].isString()) judgeErr = display["err"].asString();
            if (display["x0"].isInt() && display["y0"].isInt() &&
                display["x1"].isInt() && display["y1"].isInt()) {
                s.hasLastMove = true;
                s.lastMove = rules::Move{ display["x0"].asInt(), display["y0"].asInt(),
                                          display["x1"].asInt(), display["y1"].asInt() };
            }
        }
        if (!boardSet) {
            int color = requestColorOfFrame(*lastFrame);
            if (color >= 0) {
                const std::string key = color == 0 ? "0" : "1";
                if (parseBoardArray((*lastFrame)["content"][key]["board"], s.board)) boardSet = true;
            }
        }
    }
    if (!boardSet) {
        int start = (log.size() % 2 == 1) ? (int)log.size() - 1 : (int)log.size() - 2;
        for (int i = start; i >= 0; i -= 2) {
            const Json::Value& f = log[(Json::ArrayIndex)i]["output"];
            if (f.isObject() && parseBoardArray(f["display"]["board"], s.board)) {
                boardSet = true;
                break;
            }
        }
    }

    std::string reason;
    if (computerAbnormal_) {
        reason = "电脑异常：" + (finishErr_.empty() ? std::string("未知原因") : finishErr_);
    } else if (!judgeErr.empty()) {
        if (judgeErr == "INVALIDMOVE") reason = "非法着法";
        else if (judgeErr == "INVALIDLAYOUT") reason = "初始布局非法";
        else if (judgeErr.rfind("INVALID_INPUT", 0) == 0) reason = "输入非法";
        else reason = judgeErr;
    } else if (winner_ == 0 || winner_ == 1) {
        if (boardSet) {
            if (winner_ == 0 && s.board[rules::N - 1][rules::N - 1] > 0) reason = "到达目标角";
            else if (winner_ == 1 && s.board[0][0] < 0) reason = "到达目标角";
            else if (rules::countPieces(s.board, winner_ == 0 ? 1 : 0) == 0) reason = "吃光对方棋子";
            else reason = "对方异常";
        }
    } else if (winner_ == 2) {
        reason = judgeErr == "INVALIDLAYOUT" ? "双方布局均非法" : "平局";
    }
    s.finishReason = reason;
    std::string who = winner_ == 0 ? "红方获胜" : (winner_ == 1 ? "蓝方获胜" : (winner_ == 2 ? "平局" : "对局结束"));
    s.statusText = reason.empty() ? who : who + "：" + reason;
    return s;
}

// 把当前对局（配置与 log）保存为 JSON 存档文件
bool GameEngine::saveToFile(const std::string& path, std::string& err) const
{
    err.clear();
    if (phase == Phase::Idle) {
        err = "没有可保存的对局";
        return false;
    }
    Json::Value root(Json::objectValue);
    root["format"] = "EinsteinGo";
    root["version"] = 1;
    root["savedAt"] = currentTimeString();
    Json::Value& config = root["config"];
    config["pve"] = cfg.pve;
    config["botRandomLayout"] = cfg.botRandomLayout;
    config["players"] = Json::Value(Json::arrayValue);
    for (int color = 0; color < 2; ++color) {
        Json::Value player(Json::objectValue);
        player["color"] = color;
        bool isBot = cfg.players[color].type == PlayerType::Bot;
        player["type"] = isBot ? "bot" : "human";
        player["name"] = isBot ? "电脑" : "玩家";
        if (isBot) player["level"] = cfg.players[color].level;
        config["players"].append(player);
    }
    bool finished = (phase == Phase::Finished);
    root["status"] = finished ? "finished" : "playing";
    root["winner"] = finished ? winner_ : -1;
    if (finished && computerAbnormal_) root["finishErr"] = finishErr_;
    root["log"] = log;
    if (phase == Phase::Layout) {
        Json::Value pending(Json::objectValue);
        bool any = false;
        for (int color = 0; color < 2; ++color) {
            if (layoutSubmitted[color]) {
                pending[color == 0 ? "0" : "1"] = layoutResp[color];
                any = true;
            }
        }
        if (any) root["pendingLayout"] = pending;
    }

    std::string content;
    {
        Json::FastWriter writer;
        content = writer.write(root);
    }

    std::filesystem::path filePath = pathFromUtf8(path);
    std::error_code ec;
    std::filesystem::path parent = filePath.parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);
    std::filesystem::path tempPath = filePath;
    tempPath += L".tmp";

    {
        std::ofstream ofs(tempPath, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            err = "无法写入文件";
            return false;
        }
        ofs.write(content.data(), (std::streamsize)content.size());
        ofs.close();
        if (!ofs) {
            std::filesystem::remove(tempPath, ec);
            err = "写入文件失败";
            return false;
        }
    }
    std::filesystem::rename(tempPath, filePath, ec);
    if (ec) {
        std::error_code removeEc;
        std::filesystem::remove(filePath, removeEc);
        ec.clear();
        std::filesystem::rename(tempPath, filePath, ec);
        if (ec) {
            std::filesystem::remove(tempPath, removeEc);
            err = "替换文件失败";
            return false;
        }
    }
    return true;
}

// 从 JSON 存档文件恢复对局状态，失败时回滚到读档前的状态
bool GameEngine::loadFromFile(const std::string& path, std::string& err)
{
    err.clear();
    std::filesystem::path filePath = pathFromUtf8(path);
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs) {
        err = "无法打开文件";
        return false;
    }
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    ifs.close();

    Json::Reader reader;
    Json::Value root;
    if (!reader.parse(content, root) || !root.isObject()) {
        err = "文件不是有效的 JSON";
        return false;
    }
    if (!root["format"].isString() || root["format"].asString() != "EinsteinGo") {
        err = "不是 EinsteinGo 存档";
        return false;
    }
    if (!root["log"].isArray()) {
        err = "存档缺少 log";
        return false;
    }
    const Json::Value& rootConfig = root["config"];
    if (!rootConfig.isObject()) {
        err = "存档缺少 config";
        return false;
    }
    const Json::Value& players = rootConfig["players"];
    if (!players.isArray() || players.size() != 2) {
        err = "存档玩家配置非法";
        return false;
    }
    GameConfig newConfig;
    newConfig.pve = rootConfig["pve"].isBool() ? rootConfig["pve"].asBool() : false;
    newConfig.botRandomLayout = rootConfig["botRandomLayout"].isBool() ? rootConfig["botRandomLayout"].asBool() : false;
    for (int color = 0; color < 2; ++color) {
        const Json::Value& p = players[color];
        std::string type = p["type"].isString() ? p["type"].asString() : "";
        if (type == "bot") {
            newConfig.players[color].type = PlayerType::Bot;
            newConfig.players[color].level = p["level"].isString() ? p["level"].asString() : "hard";
            const std::string& level = newConfig.players[color].level;
            if (level != "easy" && level != "medium" && level != "hard")
                newConfig.players[color].level = "hard";
        } else if (type == "human") {
            newConfig.players[color].type = PlayerType::Human;
            newConfig.players[color].level = "hard";
        } else {
            err = "存档玩家类型非法";
            return false;
        }
    }
    const Json::Value& newLog = root["log"];
    if (newLog.size() == 0 || newLog.size() % 2 == 0) {
        err = "存档 log 不完整";
        return false;
    }
    const Json::Value& lastOutput = newLog[newLog.size() - 1]["output"];
    if (!lastOutput.isObject()) {
        err = "存档 log 帧非法";
        return false;
    }
    std::string lastCommand = lastOutput["command"].isString() ? lastOutput["command"].asString() : "";
    if (lastCommand != "request" && lastCommand != "finish") {
        err = "存档 log 帧非法";
        return false;
    }

    // 备份当前状态，失败时回滚
    Json::Value oldLog = log;
    GameConfig oldConfig = cfg;
    Phase oldPhase = phase;
    bool oldSubmitted[2] = { layoutSubmitted[0], layoutSubmitted[1] };
    Json::Value oldResp[2] = { layoutResp[0], layoutResp[1] };
    int oldWinner = winner_;
    bool oldAbnormal = computerAbnormal_;
    std::string oldFinishErr = finishErr_;
    // 回滚到读档前的引擎状态
    auto restore = [&]() {
        log = oldLog;
        cfg = oldConfig;
        phase = oldPhase;
        layoutSubmitted[0] = oldSubmitted[0];
        layoutSubmitted[1] = oldSubmitted[1];
        layoutResp[0] = oldResp[0];
        layoutResp[1] = oldResp[1];
        winner_ = oldWinner;
        computerAbnormal_ = oldAbnormal;
        finishErr_ = oldFinishErr;
    };

    cfg = newConfig;
    log = newLog;
    phase = Phase::Idle;
    layoutSubmitted[0] = layoutSubmitted[1] = false;
    layoutResp[0] = Json::Value(Json::objectValue);
    layoutResp[1] = Json::Value(Json::objectValue);
    winner_ = -1;
    computerAbnormal_ = false;
    finishErr_.clear();

    std::string status = root["status"].isString() ? root["status"].asString() : "playing";
    if (status == "finished" && lastCommand != "finish") {
        phase = Phase::Finished;
        winner_ = root["winner"].isInt() ? root["winner"].asInt() : -1;
        computerAbnormal_ = root.isMember("finishErr");
        finishErr_ = root["finishErr"].isString() ? root["finishErr"].asString() : "";
        return true;
    }

    if (lastCommand == "request" && isLayoutRequest(lastOutput) && root["pendingLayout"].isObject()) {
        const Json::Value& pending = root["pendingLayout"];
        for (int color = 0; color < 2; ++color) {
            const std::string key = color == 0 ? "0" : "1";
            if (pending.isObject() && pending.isMember(key) && pending[key].isObject()) {
                Json::Value normalized;
                std::string lerr;
                if (!normalizeLayoutResponse(pending[key], normalized, lerr)) {
                    restore();
                    err = "存档布局数据非法";
                    return false;
                }
                layoutResp[color] = normalized;
                layoutSubmitted[color] = true;
            }
        }
    }

    std::string advanceErr;
    if (!advance(advanceErr)) {
        restore();
        err = advanceErr.empty() ? "读档后恢复失败" : advanceErr;
        return false;
    }
    return true;
}

namespace {

// 由 log 重建回放数据（初始局面 + 每一步的棋盘与着法）
bool buildReplayCore(const Json::Value& log, bool appendAbnormalResult, int abnormalWinner,
    const std::string& abnormalErr, ReplayData& out, std::string& err)
{
    err.clear();
    out = ReplayData();
    if (!log.isArray() || log.size() < 2) {
        err = "对局尚未完成布局";
        return false;
    }

    // 从玩家响应帧中解析布局编码（支持 code 或 layout 数组两种写法）
    auto readLayoutCode = [](const Json::Value& playerEntry, int& code) -> bool {
        const Json::Value& resp = playerEntry["response"];
        if (!resp.isObject()) return false;
        if (resp["code"].isIntegral()) {
            int c = resp["code"].asInt();
            int permutation[6];
            if (!rules::decodeLayout(c, permutation)) return false;
            code = c;
            return true;
        }
        if (resp["layout"].isArray() && resp["layout"].size() == 6) {
            int permutation[6];
            bool used[7] = { false, false, false, false, false, false, false };
            for (int i = 0; i < 6; ++i) {
                if (!resp["layout"][i].isIntegral()) return false;
                int v = resp["layout"][i].asInt();
                if (v < 1 || v > 6 || used[v]) return false;
                used[v] = true;
                permutation[i] = v;
            }
            code = rules::encodeLayout(permutation);
            return code >= 0;
        }
        return false;
    };

    int redCode = 0, blueCode = 0;
    if (!readLayoutCode(log[1]["0"], redCode) || !readLayoutCode(log[1]["1"], blueCode)) {
        err = "无法解析初始布局";
        return false;
    }
    rules::decodeLayout(redCode, out.redLayout);
    rules::decodeLayout(blueCode, out.blueLayout);

    int8_t initBoard[rules::N][rules::N];
    std::memset(initBoard, 0, sizeof(initBoard));
    rules::placeLayout(initBoard, rules::RED, out.redLayout);
    rules::placeLayout(initBoard, rules::BLUE, out.blueLayout);

    if (log.size() >= 3) {
        const Json::Value& frame = log[2]["output"];
        if (frame.isObject() && frame["display"].isObject() &&
            frame["display"]["action"].isString() &&
            frame["display"]["action"].asString() == "INIT") {
            int8_t board[rules::N][rules::N];
            if (parseBoardArray(frame["display"]["board"], board))
                std::memcpy(initBoard, board, sizeof(initBoard));
        }
    }

    ReplayFrame first;
    std::memset(first.board, 0, sizeof(first.board));
    std::memcpy(first.board, initBoard, sizeof(first.board));
    out.frames.push_back(first);

    for (size_t i = 4; i < log.size(); i += 2) {
        const Json::Value& entry = log[(Json::ArrayIndex)i];
        if (!entry.isObject() || !entry["output"].isObject()) continue;
        const Json::Value& frame = entry["output"];
        const Json::Value& display = frame["display"];
        if (!display.isObject()) continue;
        ReplayFrame rf;
        bool haveBoard = parseBoardArray(display["board"], rf.board);
        if (!haveBoard) std::memcpy(rf.board, out.frames.back().board, sizeof(rf.board));
        rf.dice = display["dice"].isInt() ? display["dice"].asInt() : 0;
        rf.color = display["color"].isInt() ? display["color"].asInt() : -1;
        rf.turn = display["turn"].isInt() ? display["turn"].asInt() : -1;
        if (display["x0"].isInt() && display["y0"].isInt() &&
            display["x1"].isInt() && display["y1"].isInt()) {
            rf.hasMove = true;
            rf.move = rules::Move{ display["x0"].asInt(), display["y0"].asInt(),
                                   display["x1"].asInt(), display["y1"].asInt() };
        }
        if (display["winner"].isInt()) rf.winner = display["winner"].asInt();
        if (display["err"].isString()) rf.err = display["err"].asString();
        out.frames.push_back(rf);
    }

    if (appendAbnormalResult && out.frames.back().winner == -1) {
        ReplayFrame rf;
        std::memcpy(rf.board, out.frames.back().board, sizeof(rf.board));
        rf.winner = abnormalWinner;
        rf.err = abnormalErr;
        out.frames.push_back(rf);
    }
    return true;
}

} // namespace

// 由当前对局的 log 生成回放数据
bool GameEngine::buildReplay(ReplayData& out, std::string& err) const
{
    return buildReplayCore(log, phase == Phase::Finished && computerAbnormal_,
        winner_, finishErr_, out, err);
}

// 从存档/回放文件读取 log 并重建回放数据
bool loadReplayFile(const std::string& path, ReplayData& out, std::string& err)
{
    err.clear();
    out = ReplayData();
    std::filesystem::path filePath = pathFromUtf8(path);
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs) {
        err = "无法打开回放文件";
        return false;
    }
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    ifs.close();
    Json::Reader reader;
    Json::Value root;
    if (!reader.parse(content, root) || !root.isObject() ||
        !root["format"].isString() || root["format"].asString() != "EinsteinGo") {
        err = "不是 EinsteinGo 回放文件";
        return false;
    }
    if (!root["log"].isArray()) {
        err = "回放文件缺少 log";
        return false;
    }
    bool finished = root["status"].isString() && root["status"].asString() == "finished";
    bool abnormal = finished && root.isMember("finishErr");
    int winner = root["winner"].isInt() ? root["winner"].asInt() : -1;
    std::string finishErr = root["finishErr"].isString() ? root["finishErr"].asString() : "";
    return buildReplayCore(root["log"], abnormal, winner, finishErr, out, err);
}

// 获取当前可执行文件所在目录（UTF-8）
std::string exeDirectory()
{
    std::vector<wchar_t> buffer(32768);
    DWORD len = GetModuleFileNameW(nullptr, buffer.data(), (DWORD)buffer.size());
    if (len == 0) return ".";
    std::filesystem::path path(std::wstring(buffer.data(), len));
    return pathToUtf8(path.parent_path());
}

// 获取存档目录路径（exe 同目录下的 saves）
std::string savesDirectory()
{
    std::filesystem::path path = pathFromUtf8(exeDirectory());
    path /= L"saves";
    return pathToUtf8(path);
}

// 获取回放目录路径（exe 同目录下的 replays）
std::string replaysDirectory()
{
    std::filesystem::path path = pathFromUtf8(exeDirectory());
    path /= L"replays";
    return pathToUtf8(path);
}

// 生成以当前时间戳命名的存档文件名
std::string makeTimestampFilename()
{
    return timestampFileString() + ".json";
}

// 列出目录下所有 EinsteinGo 对局文件及其概要信息
std::vector<GameFileInfo> listGameFiles(const std::string& dir, std::string& err)
{
    err.clear();
    std::vector<GameFileInfo> result;
    std::filesystem::path directory = pathFromUtf8(dir);
    std::error_code ec;
    if (!std::filesystem::exists(directory, ec)) return result;
    std::filesystem::directory_iterator it(
        directory, std::filesystem::directory_options::skip_permission_denied, ec);
    std::filesystem::directory_iterator end;
    if (ec) {
        err = "无法读取目录";
        return result;
    }
    for (; it != end; it.increment(ec)) {
        if (ec) break;
        std::error_code fileEc;
        if (!it->is_regular_file(fileEc) || fileEc) continue;
        std::filesystem::path path = it->path();
        if (path.extension() != L".json") continue;
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) continue;
        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        ifs.close();
        Json::Reader reader;
        Json::Value root;
        if (!reader.parse(content, root) || !root.isObject()) continue;
        if (!root["format"].isString() || root["format"].asString() != "EinsteinGo") continue;

        GameFileInfo info;
        info.fileName = pathToUtf8(path.filename());
        info.savedAt = root["savedAt"].isString() ? root["savedAt"].asString() : "";
        info.finished = root["status"].isString() && root["status"].asString() == "finished";
        info.winner = root["winner"].isInt() ? root["winner"].asInt() : -1;

        const Json::Value& config = root["config"];
        bool pve = config["pve"].isBool() && config["pve"].asBool();
        if (pve) {
            int humanColor = -1;
            std::string botLevel = "hard";
            if (config["players"].isArray() && config["players"].size() == 2) {
                for (int i = 0; i < 2; ++i) {
                    std::string type = config["players"][i]["type"].isString()
                        ? config["players"][i]["type"].asString() : "";
                    if (type == "human") humanColor = i;
                    else if (type == "bot" && config["players"][i]["level"].isString())
                        botLevel = config["players"][i]["level"].asString();
                }
            }
            std::string levelText = botLevel == "easy" ? "简单" : (botLevel == "medium" ? "普通" : "困难");
            std::string colorText = humanColor == 0 ? "红" : "蓝";
            info.summary = "人机 · 玩家执" + colorText + " · 电脑(" + levelText + ")";
        } else {
            info.summary = "玩家对战";
        }
        result.push_back(info);
    }
    // 按文件名降序排序，让最新的存档排在前面
    std::sort(result.begin(), result.end(), [](const GameFileInfo& a, const GameFileInfo& b) {
        return a.fileName > b.fileName;
    });
    return result;
}
