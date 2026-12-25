#pragma once

#include "jsoncpp/json.h"
#include "rules.h"

#include <cstdint>
#include <string>
#include <vector>

enum class PlayerType { Human, Bot };

struct PlayerConfig {
    PlayerType type = PlayerType::Human;
    std::string level = "hard";
};

struct GameConfig {
    bool pve = false;                 // false: 玩家对战；true: 人机对战
    PlayerConfig players[2];          // 0 红、1 蓝
    bool botRandomLayout = false;
    long long botSeed = -1;           // >= 0 时用于测试复现
    int maxMoves = -1;                // >= 0 时限制自动走子步数（--simulate 用）
};

enum class Phase { Idle, Layout, Moving, Finished };

struct ReplayFrame {
    int8_t board[rules::N][rules::N];
    int dice = 0;
    int color = -1;
    int turn = -1;
    bool hasMove = false;
    rules::Move move;
    int winner = -1;
    std::string err;
};

struct ReplayData {
    int redLayout[6] = { 1, 2, 3, 4, 5, 6 };
    int blueLayout[6] = { 1, 2, 3, 4, 5, 6 };
    std::vector<ReplayFrame> frames;
};

class GameEngine {
public:
    GameEngine();

    bool startNewGame(const GameConfig& cfg, std::string& err);
    // 同步推进流程，直到需要人类操作、对局结束，或到达 move 上限
    bool advance(std::string& err);

    bool submitHumanLayout(int color, const Json::Value& layoutResponse, std::string& err);
    bool submitHumanLayoutCode(int color, int code, std::string& err);
    bool submitHumanMove(int color, const rules::Move& mv, std::string& err);
    bool undo(std::string& err);

    bool saveToFile(const std::string& path, std::string& err) const;
    bool loadFromFile(const std::string& path, std::string& err);
    bool buildReplay(ReplayData& out, std::string& err) const;

    struct Snapshot {
        Phase phase = Phase::Idle;
        int8_t board[rules::N][rules::N];
        int turnColor = -1;            // 当前轮到谁；布局/结束为 -1
        int dice = 0;
        std::vector<int> allowedNumbers;
        rules::Move lastMove;
        bool hasLastMove = false;
        int winner = -1;               // -1 未结束，0 红，1 蓝，2 平局
        bool waitingLayout = false;
        int layoutColor = -1;
        bool canUndo = false;
        std::string statusText;
        std::string finishReason;
        Snapshot();
    };
    Snapshot snapshot() const;

    const GameConfig& config() const { return cfg; }
    const Json::Value& rawLog() const { return log; }
    int movesPlayed() const;
    Phase currentPhase() const { return phase; }

private:
    Json::Value log;                   // 唯一事实来源（Json::Value 数组）
    GameConfig cfg;
    Phase phase = Phase::Idle;
    bool layoutSubmitted[2] = { false, false };
    Json::Value layoutResp[2];
    int winner_ = -1;
    bool computerAbnormal_ = false;
    std::string finishErr_;
    unsigned botCallCounter = 0;

    Json::Value callJudge(std::string& err) const;
    Json::Value callBot(int color, const Json::Value& request, std::string& err);
    void markComputerAbnormal(int loserColor, const std::string& reason);
};

// ---- 文件路径与列表辅助（引擎提供，界面只负责显示）----
// 从导出的 JSON 文件读取回放数据（不推进对局、不需要引擎实例）
bool loadReplayFile(const std::string& path, ReplayData& out, std::string& err);

std::string exeDirectory();
std::string savesDirectory();
std::string replaysDirectory();
std::string makeTimestampFilename();

struct GameFileInfo {
    std::string fileName;
    std::string savedAt;
    std::string summary;               // UTF-8
    bool finished = false;
    int winner = -1;
};
std::vector<GameFileInfo> listGameFiles(const std::string& dir, std::string& err);
