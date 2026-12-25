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

namespace
{

// 将 UTF-8 字符串转换为宽字符（UTF-16）字符串
std::wstring utf8ToWide(const std::string &text)
{
    if (text.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring wide((size_t)len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), &wide[0], len);
    return wide;
}

// 将宽字符（UTF-16）字符串转换为 UTF-8 字符串
std::string wideToUtf8(const std::wstring &wide)
{
    if (wide.empty()) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return std::string();
    std::string text((size_t)len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), &text[0], len, nullptr, nullptr);
    return text;
}

// 由 UTF-8 字符串构造文件系统路径对象
std::filesystem::path pathFromUtf8(const std::string &text)
{
    return std::filesystem::path(utf8ToWide(text));
}

// 将文件系统路径对象转换为 UTF-8 字符串
std::string pathToUtf8(const std::filesystem::path &path)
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

// 把 JSON 棋盘数组读入 5×5 的 int8 棋盘
void readBoard(const Json::Value &source, int8_t out[rules::N][rules::N])
{
    for (int row = 0; row < rules::N; ++row)
        for (int col = 0; col < rules::N; ++col) out[row][col] = (int8_t)source[row][col].asInt();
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
    return log.size() >= 5 ? (int)((log.size() - 3) / 2) : 0;
}

// 把 log 交给裁判重放，返回新的裁判帧
Json::Value GameEngine::callJudge() const
{
    Json::Value input(Json::objectValue);
    input["log"] = log;
    return runJudge(input);
}

// 按难度与布局选项调用机器人，返回其响应
Json::Value GameEngine::callBot(int color, const Json::Value &request)
{
    Json::Value input(Json::objectValue);
    input["request"] = request;
    Json::Value &options = input["options"];
    options["level"] = cfg.players[color].level;
    if (request["phase"].asString() == "layout") options["layout"] = cfg.botRandomLayout ? "random" : "fixed";
    Json::Value output = runBot(input);
    return output["response"];
}

// 用给定配置重置状态并开始新对局，推进到第一个待处理状态
void GameEngine::startNewGame(const GameConfig &newConfig)
{
    cfg = newConfig;
    log = Json::Value(Json::arrayValue);
    phase = Phase::Idle;
    layoutSubmitted[0] = layoutSubmitted[1] = false;
    layoutResp[0] = Json::Value(Json::objectValue);
    layoutResp[1] = Json::Value(Json::objectValue);
    winner_ = -1;
    advance();
}

// 循环推进对局，直到需要人类操作或对局结束
void GameEngine::advance()
{
    while (true) {
        if (log.size() == 0 || log.size() % 2 == 0) {
            Json::Value entry(Json::objectValue);
            entry["output"] = callJudge();
            log.append(entry);
        }

        const Json::Value &frame = log[(Json::ArrayIndex)(log.size() - 1)]["output"];
        if (frame["command"].asString() == "finish") {
            phase = Phase::Finished;
            winner_ = frame["display"]["winner"].asInt();
            return;
        }

        if (frame["display"]["action"].asString() == "WAIT_LAYOUT") {
            for (int color = 0; color < 2; ++color) {
                if (layoutSubmitted[color] || cfg.players[color].type != PlayerType::Bot) continue;
                layoutResp[color] = callBot(color, frame["content"][color == 0 ? "0" : "1"]);
                layoutSubmitted[color] = true;
            }
            bool waiting = false;
            for (int color = 0; color < 2; ++color) {
                if (!layoutSubmitted[color] && cfg.players[color].type == PlayerType::Human) {
                    waiting = true;
                    break;
                }
            }
            if (waiting) {
                phase = Phase::Layout;
                return;
            }
            Json::Value responseFrame(Json::objectValue);
            for (int color = 0; color < 2; ++color)
                responseFrame[color == 0 ? "0" : "1"]["response"] = layoutResp[color];
            log.append(responseFrame);
            continue;
        }

        int color = frame["content"]["0"].isObject() ? 0 : 1;
        if (cfg.players[color].type == PlayerType::Bot) {
            Json::Value responseFrame(Json::objectValue);
            responseFrame[color == 0 ? "0" : "1"]["response"] =
                callBot(color, frame["content"][color == 0 ? "0" : "1"]);
            log.append(responseFrame);
            continue;
        }

        phase = Phase::Moving;
        return;
    }
}

// 提交人类玩家的布局编码并继续推进对局
void GameEngine::submitHumanLayout(int color, int code)
{
    Json::Value response(Json::objectValue);
    response["code"] = code;
    layoutResp[color] = response;
    layoutSubmitted[color] = true;
    advance();
}

// 提交人类玩家的着法并继续推进对局
void GameEngine::submitHumanMove(int color, const rules::Move &mv)
{
    Json::Value responseFrame(Json::objectValue);
    Json::Value &body = responseFrame[color == 0 ? "0" : "1"]["response"];
    body["x0"] = mv.x0;
    body["y0"] = mv.y0;
    body["x1"] = mv.x1;
    body["y1"] = mv.y1;
    log.append(responseFrame);
    advance();
}

// 截断 log 回退到上一次轮到人类的回合（悔棋）
void GameEngine::undo()
{
    size_t keep = cfg.pve ? log.size() - 4 : log.size() - 2;
    Json::Value newLog(Json::arrayValue);
    for (size_t i = 0; i < keep; ++i) newLog.append(log[(Json::ArrayIndex)i]);
    log = newLog;
}

// 由 log 派生界面显示所需的当前对局快照
GameEngine::Snapshot GameEngine::snapshot() const
{
    Snapshot s;
    s.phase = phase;
    s.winner = winner_;

    if (phase == Phase::Idle) {
        s.statusText = "未开始对局";
        return s;
    }

    if (phase == Phase::Layout) {
        s.waitingLayout = true;
        int waiting = (!layoutSubmitted[0] && cfg.players[0].type == PlayerType::Human) ? 0 : 1;
        s.layoutColor = waiting;
        s.statusText = waiting == 0 ? "红方布置初始布局" : "蓝方布置初始布局";
        return s;
    }

    if (phase == Phase::Moving) {
        const Json::Value &frame = log[(Json::ArrayIndex)(log.size() - 1)]["output"];
        int color = frame["content"]["0"].isObject() ? 0 : 1;
        const Json::Value &request = frame["content"][color == 0 ? "0" : "1"];
        readBoard(request["board"], s.board);
        s.turnColor = color;
        s.dice = request["dice"].asInt();
        s.allowedNumbers = rules::allowedNumbers(s.board, color, s.dice);
        const Json::Value &display = frame["display"];
        if (display["x0"].isInt()) {
            s.hasLastMove = true;
            s.lastMove = rules::Move{ display["x0"].asInt(), display["y0"].asInt(), display["x1"].asInt(),
                                      display["y1"].asInt() };
        }
        s.statusText = std::string(color == 0 ? "红方" : "蓝方") + "（玩家）回合，骰子 " + std::to_string(s.dice);
        s.canUndo = cfg.pve ? log.size() >= 7 : log.size() >= 5;
        return s;
    }

    // Finished
    const Json::Value &display = log[(Json::ArrayIndex)(log.size() - 1)]["output"]["display"];
    readBoard(display["board"], s.board);
    if (display["x0"].isInt()) {
        s.hasLastMove = true;
        s.lastMove =
            rules::Move{ display["x0"].asInt(), display["y0"].asInt(), display["x1"].asInt(), display["y1"].asInt() };
    }
    bool reached = winner_ == 0 ? s.board[rules::N - 1][rules::N - 1] > 0 : s.board[0][0] < 0;
    s.finishReason = reached ? "到达目标角" : "吃光对方棋子";
    s.statusText = std::string(winner_ == 0 ? "红方获胜" : "蓝方获胜") + "：" + s.finishReason;
    return s;
}

// 把当前对局（配置与 log）保存为 JSON 存档文件
bool GameEngine::saveToFile(const std::string &path, std::string &err) const
{
    err.clear();
    Json::Value root(Json::objectValue);
    root["format"] = "EinsteinGo";
    root["version"] = 1;
    root["savedAt"] = currentTimeString();
    Json::Value &config = root["config"];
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

// 从 JSON 存档文件恢复对局状态
bool GameEngine::loadFromFile(const std::string &path, std::string &err)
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
    if (root["format"].asString() != "EinsteinGo") {
        err = "不是 EinsteinGo 存档";
        return false;
    }
    if (!root["log"].isArray()) {
        err = "存档缺少 log";
        return false;
    }

    const Json::Value &rootConfig = root["config"];
    GameConfig newConfig;
    newConfig.pve = rootConfig["pve"].asBool();
    newConfig.botRandomLayout = rootConfig["botRandomLayout"].asBool();
    for (int color = 0; color < 2; ++color) {
        const Json::Value &p = rootConfig["players"][color];
        if (p["type"].asString() == "bot") {
            newConfig.players[color].type = PlayerType::Bot;
            newConfig.players[color].level = p["level"].asString();
        }
    }

    cfg = newConfig;
    log = root["log"];
    phase = Phase::Idle;
    layoutSubmitted[0] = layoutSubmitted[1] = false;
    layoutResp[0] = Json::Value(Json::objectValue);
    layoutResp[1] = Json::Value(Json::objectValue);
    winner_ = -1;

    if (root["pendingLayout"].isObject()) {
        const Json::Value &pending = root["pendingLayout"];
        for (int color = 0; color < 2; ++color) {
            const std::string key = color == 0 ? "0" : "1";
            if (pending.isMember(key)) {
                layoutResp[color] = pending[key];
                layoutSubmitted[color] = true;
            }
        }
    }

    advance();
    return true;
}

namespace
{

// 由 log 重建回放数据（初始局面 + 每一步的棋盘与着法）
void buildReplayCore(const Json::Value &log, ReplayData &out)
{
    out = ReplayData();
    int redCode = log[1]["0"]["response"]["code"].asInt();
    int blueCode = log[1]["1"]["response"]["code"].asInt();
    rules::decodeLayout(redCode, out.redLayout);
    rules::decodeLayout(blueCode, out.blueLayout);

    ReplayFrame first;
    readBoard(log[2]["output"]["display"]["board"], first.board);
    out.frames.push_back(first);

    for (size_t i = 4; i < log.size(); i += 2) {
        const Json::Value &display = log[(Json::ArrayIndex)i]["output"]["display"];
        ReplayFrame rf;
        readBoard(display["board"], rf.board);
        rf.dice = display["dice"].asInt();
        rf.color = display["color"].asInt();
        rf.turn = display["turn"].asInt();
        if (display["x0"].isInt()) {
            rf.hasMove = true;
            rf.move = rules::Move{ display["x0"].asInt(), display["y0"].asInt(), display["x1"].asInt(),
                                   display["y1"].asInt() };
        }
        if (display["winner"].isInt()) rf.winner = display["winner"].asInt();
        out.frames.push_back(rf);
    }
}

} // namespace

// 由当前对局的 log 生成回放数据
ReplayData GameEngine::buildReplay() const
{
    ReplayData out;
    buildReplayCore(log, out);
    return out;
}

// 从存档/回放文件读取 log 并重建回放数据
bool loadReplayFile(const std::string &path, ReplayData &out, std::string &err)
{
    err.clear();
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
    if (!reader.parse(content, root) || !root.isObject() || root["format"].asString() != "EinsteinGo") {
        err = "不是 EinsteinGo 回放文件";
        return false;
    }
    const Json::Value &log = root["log"];
    if (!log.isArray() || log.size() < 3) {
        err = "回放文件缺少对局记录";
        return false;
    }
    buildReplayCore(log, out);
    return true;
}

// 获取当前可执行文件所在目录（UTF-8）
std::string exeDirectory()
{
    std::vector<wchar_t> buffer(32768);
    DWORD len = GetModuleFileNameW(nullptr, buffer.data(), (DWORD)buffer.size());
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
std::vector<GameFileInfo> listGameFiles(const std::string &dir, std::string &err)
{
    err.clear();
    std::vector<GameFileInfo> result;
    std::filesystem::path directory = pathFromUtf8(dir);
    std::error_code ec;
    if (!std::filesystem::exists(directory, ec)) return result;
    std::filesystem::directory_iterator it(directory, std::filesystem::directory_options::skip_permission_denied, ec);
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
        if (root["format"].asString() != "EinsteinGo") continue;

        GameFileInfo info;
        info.fileName = pathToUtf8(path.filename());
        info.savedAt = root["savedAt"].asString();
        info.finished = root["status"].asString() == "finished";
        info.winner = root["winner"].asInt();

        const Json::Value &config = root["config"];
        if (config["pve"].asBool()) {
            int humanColor = config["players"][0]["type"].asString() == "human" ? 0 : 1;
            std::string botLevel = config["players"][1 - humanColor]["level"].asString();
            std::string levelText = botLevel == "easy" ? "简单" : (botLevel == "medium" ? "普通" : "困难");
            info.summary = "人机 · 玩家执" + std::string(humanColor == 0 ? "红" : "蓝") + " · 电脑(" + levelText + ")";
        }
        else {
            info.summary = "玩家对战";
        }
        result.push_back(info);
    }
    // 按文件名降序排序，让最新的存档排在前面
    std::sort(result.begin(), result.end(),
              [](const GameFileInfo &a, const GameFileInfo &b) { return a.fileName > b.fileName; });
    return result;
}
