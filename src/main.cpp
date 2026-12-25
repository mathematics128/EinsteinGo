#include "embedded.h"
#include "engine.h"
#include "rules.h"
#include "ui.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

using namespace std;

static int gChecks = 0;
static int gFailures = 0;

// 断言辅助函数：登记一次检查，条件不成立时打印失败项名称并累计失败数
static void expect(bool condition, const string& name)
{
    ++gChecks;
    if (!condition) {
        ++gFailures;
        cout << "[FAIL] " << name << "\n";
    }
}

// 安全读取 JSON 对象中的字符串字段，类型不符或字段缺失时返回空字符串
static string getString(const Json::Value& value, const char* key)
{
    return value.isObject() && value[key].isString() ? value[key].asString() : string();
}

// ---------------- 规则测试 ----------------
// 测试 rules.h 的规则函数：布局编解码、骰子可选棋子、走子合法性、吃子、胜负判定
static void testRules()
{
    for (int code = 0; code < 720; ++code) {
        int permutation[6];
        bool ok = rules::decodeLayout(code, permutation);
        if (!ok || rules::encodeLayout(permutation) != code) {
            expect(false, "decode/encode roundtrip failed at code " + to_string(code));
            return;
        }
    }
    expect(true, "decode/encode roundtrip for all 0..719");
    int permutation[6];
    expect(!rules::decodeLayout(-1, permutation), "decode rejects -1");
    expect(!rules::decodeLayout(720, permutation), "decode rejects 720");
    expect(rules::decodeLayout(153, permutation) && rules::encodeLayout(permutation) == 153, "decode 153");
    expect(rules::decodeLayout(566, permutation) && rules::encodeLayout(permutation) == 566, "decode 566");

    int8_t board[5][5];
    memset(board, 0, sizeof(board));
    board[0][0] = 1;
    board[0][1] = 3;
    board[1][0] = 5;
    board[4][4] = -2;
    board[3][4] = -4;
    board[4][2] = -6;

    auto allowed = rules::allowedNumbers(board, rules::RED, 3);
    expect(allowed.size() == 1 && allowed[0] == 3, "allowed exact dice");
    allowed = rules::allowedNumbers(board, rules::RED, 2);
    expect(allowed.size() == 2 && allowed[0] == 1 && allowed[1] == 3, "allowed nearest lower and higher");
    allowed = rules::allowedNumbers(board, rules::RED, 4);
    expect(allowed.size() == 2 && allowed[0] == 3 && allowed[1] == 5, "allowed borders both sides");
    allowed = rules::allowedNumbers(board, rules::RED, 6);
    expect(allowed.size() == 1 && allowed[0] == 5, "allowed only lower");
    allowed = rules::allowedNumbers(board, rules::BLUE, 1);
    expect(allowed.size() == 1 && allowed[0] == 2, "allowed only higher");
    int8_t empty[5][5];
    memset(empty, 0, sizeof(empty));
    expect(rules::allowedNumbers(empty, rules::RED, 3).empty(), "allowed empty board");

    expect(rules::isLegalMove(board, rules::RED, 3, 0, 1, 0, 2), "red right");
    expect(rules::isLegalMove(board, rules::RED, 3, 0, 1, 1, 1), "red down");
    expect(rules::isLegalMove(board, rules::RED, 3, 0, 1, 1, 2), "red diagonal");
    expect(!rules::isLegalMove(board, rules::RED, 3, 0, 1, 0, 0), "red left illegal");
    expect(!rules::isLegalMove(board, rules::RED, 3, 0, 1, 2, 3), "red jump illegal");
    expect(!rules::isLegalMove(board, rules::RED, 3, 0, 1, 1, 0), "red target own illegal?");
    expect(!rules::isLegalMove(board, rules::RED, 3, 4, 4, 3, 4), "red cannot move blue");
    expect(rules::isLegalMove(board, rules::RED, 2, 0, 1, 0, 2), "dice 2 allows nearest higher piece 3");
    expect(!rules::isLegalMove(board, rules::RED, 4, 0, 0, 0, 1), "dice 4 disallows piece 1");
    expect(rules::isLegalMove(board, rules::BLUE, 2, 4, 4, 4, 3), "blue left");
    expect(rules::isLegalMove(board, rules::BLUE, 2, 4, 4, 3, 4), "blue up");
    expect(rules::isLegalMove(board, rules::BLUE, 2, 4, 4, 3, 3), "blue diagonal");
    expect(!rules::isLegalMove(board, rules::BLUE, 2, 4, 4, 4, 4), "blue stay illegal");
    expect(!rules::isLegalMove(board, rules::BLUE, 2, 0, 0, 0, 1), "blue out of bounds");
    expect(!rules::isLegalMove(board, rules::BLUE, 2, 0, 0, 1, 0), "blue wrong direction");

    // 目标格己方/敌方均可被吃
    int8_t capture[5][5];
    memset(capture, 0, sizeof(capture));
    capture[1][1] = 1;
    capture[1][2] = 3;
    capture[2][2] = -3;
    int8_t copy[5][5];
    memcpy(copy, capture, sizeof(capture));
    expect(rules::applyMove(copy, rules::RED, 1, 1, 1, 1, 2), "capture own allowed");
    expect(copy[1][1] == 0 && copy[1][2] == 1, "capture own result");
    expect(rules::countPieces(copy, rules::RED) == 1, "capture own count");
    memcpy(copy, capture, sizeof(capture));
    expect(rules::applyMove(copy, rules::RED, 1, 1, 1, 2, 2), "capture enemy allowed");
    expect(copy[1][1] == 0 && copy[2][2] == 1, "capture enemy result");
    expect(rules::countPieces(copy, rules::BLUE) == 0, "capture enemy count");

    int8_t winBoard[5][5];
    memset(winBoard, 0, sizeof(winBoard));
    winBoard[4][4] = 1;
    winBoard[0][0] = -1;
    expect(rules::hasWon(winBoard, rules::RED), "red goal corner");
    expect(rules::hasWon(winBoard, rules::BLUE), "blue goal corner");
    memset(winBoard, 0, sizeof(winBoard));
    winBoard[0][0] = 2;
    expect(rules::hasWon(winBoard, rules::RED), "red wins by eliminating blue");
    expect(!rules::hasWon(winBoard, rules::BLUE), "blue not won");

    int permRed[6], permBlue[6];
    int8_t layoutBoard[5][5];
    memset(layoutBoard, 0, sizeof(layoutBoard));
    rules::decodeLayout(153, permRed);
    rules::decodeLayout(566, permBlue);
    rules::placeLayout(layoutBoard, rules::RED, permRed);
    rules::placeLayout(layoutBoard, rules::BLUE, permBlue);
    expect(rules::countPieces(layoutBoard, rules::RED) == 6, "red layout 6 pieces");
    expect(rules::countPieces(layoutBoard, rules::BLUE) == 6, "blue layout 6 pieces");
    auto moves = rules::legalMoves(layoutBoard, rules::RED, 1);
    expect(!moves.empty(), "legalMoves available");
    for (const auto& m : moves)
        expect(rules::isLegalMove(layoutBoard, rules::RED, 1, m.x0, m.y0, m.x1, m.y1),
               "legalMoves agree with isLegalMove");
}

// ---------------- runJudge / runBot 测试 ----------------
// 把 JSON 中的 5×5 整数数组解析成棋盘数组，格式不符时返回 false
static bool parseBoardFromJson(const Json::Value& source, int8_t out[5][5])
{
    if (!source.isArray() || source.size() != 5) return false;
    for (int r = 0; r < 5; ++r) {
        if (!source[r].isArray() || source[r].size() != 5) return false;
        for (int c = 0; c < 5; ++c) {
            if (!source[r][c].isInt()) return false;
            out[r][c] = (int8_t)source[r][c].asInt();
        }
    }
    return true;
}

// 测试裁判 runJudge 的请求/判定流程，以及机器人 runBot 的布局与走子输出
static void testJudgeAndBot()
{
    string err;
    // 非法输入
    Json::Value badInput;
    Json::Value frame = runJudge(badInput);
    expect(getString(frame, "command") == "error", "judge rejects non-object");

    Json::Value input(Json::objectValue);
    input["log"] = Json::Value(Json::arrayValue);
    frame = runJudge(input);
    expect(getString(frame, "command") == "request", "judge empty log request");
    expect(getString(frame["display"], "action") == "WAIT_LAYOUT", "judge layout display action");
    expect(frame["content"]["0"]["phase"].asString() == "layout" &&
           frame["content"]["0"]["color"].asInt() == 0, "judge layout request red");
    expect(frame["content"]["1"]["phase"].asString() == "layout" &&
           frame["content"]["1"]["color"].asInt() == 1, "judge layout request blue");
    expect(frame["content"]["0"]["region"].isArray() && frame["content"]["0"]["region"].size() == 6,
           "judge layout region size");

    // 构造 log
    Json::Value log(Json::arrayValue);
    Json::Value entry(Json::objectValue);
    entry["output"] = frame;
    log.append(entry);
    Json::Value layoutFrame(Json::objectValue);
    layoutFrame["0"]["response"]["code"] = 153;
    layoutFrame["1"]["response"]["code"] = 566;
    log.append(layoutFrame);

    Json::Value judgeInput(Json::objectValue);
    judgeInput["log"] = log;
    frame = runJudge(judgeInput);
    expect(getString(frame, "command") == "request", "judge after layouts request");
    expect(getString(frame["display"], "action") == "INIT", "judge INIT display");
    expect(frame["content"]["0"]["phase"].asString() == "move", "judge INIT red move request");
    int dice = frame["content"]["0"]["dice"].asInt();
    expect(dice >= 1 && dice <= 6, "judge dice range");

    int8_t board[5][5];
    memset(board, 0, sizeof(board));
    int permRed[6], permBlue[6];
    rules::decodeLayout(153, permRed);
    rules::decodeLayout(566, permBlue);
    rules::placeLayout(board, rules::RED, permRed);
    rules::placeLayout(board, rules::BLUE, permBlue);
    int8_t judgeBoard[5][5];
    expect(parseBoardFromJson(frame["content"]["0"]["board"], judgeBoard), "judge request board parse");
    expect(memcmp(board, judgeBoard, sizeof(board)) == 0, "judge board matches rules layout");

    // 追加到 log 用于后续测试
    Json::Value initEntry(Json::objectValue);
    initEntry["output"] = frame;
    log.append(initEntry);

    // runBot 布局
    Json::Value layoutReqInput(Json::objectValue);
    layoutReqInput["log"] = Json::Value(Json::arrayValue);
    Json::Value layoutReq = runJudge(layoutReqInput)["content"]["0"];
    Json::Value reqInput(Json::objectValue);
    reqInput["request"] = layoutReq;
    reqInput["options"]["level"] = "easy";
    reqInput["options"]["layout"] = "fixed";
    Json::Value botOut = runBot(reqInput);
    expect(botOut["response"]["code"].asInt() == 153, "bot fixed red layout 153");
    Json::Value reqBlue(Json::objectValue);
    reqBlue["request"] = reqInput["request"];
    reqBlue["request"]["color"] = 1;
    reqBlue["options"]["level"] = "easy";
    reqBlue["options"]["layout"] = "fixed";
    botOut = runBot(reqBlue);
    expect(botOut["response"]["code"].asInt() == 566, "bot fixed blue layout 566");

    Json::Value reqRandom(Json::objectValue);
    reqRandom["request"] = reqInput["request"];
    reqRandom["options"]["level"] = "easy";
    reqRandom["options"]["layout"] = "random";
    reqRandom["options"]["seed"] = 42;
    botOut = runBot(reqRandom);
    int randomCode = botOut["response"]["code"].asInt();
    int permRandom[6];
    expect(randomCode >= 0 && randomCode < 720 && rules::decodeLayout(randomCode, permRandom),
           "bot random layout valid");
    Json::Value botOut2 = runBot(reqRandom);
    expect(botOut2["response"]["code"].asInt() == randomCode, "bot random layout deterministic seed");

    // runBot 走子
    Json::Value moveInput(Json::objectValue);
    moveInput["request"] = frame["content"]["0"];
    moveInput["options"]["level"] = "easy";
    moveInput["options"]["seed"] = 7;
    botOut = runBot(moveInput);
    int x0 = botOut["response"]["x0"].asInt();
    int y0 = botOut["response"]["y0"].asInt();
    int x1 = botOut["response"]["x1"].asInt();
    int y1 = botOut["response"]["y1"].asInt();
    expect(rules::isLegalMove(board, rules::RED, dice, x0, y0, x1, y1), "bot easy move legal");
    expect(botOut["info"]["depth"].asInt() == 1, "bot easy depth 1");

    Json::Value mediumInput = moveInput;
    mediumInput["options"]["level"] = "medium";
    botOut = runBot(mediumInput);
    expect(rules::isLegalMove(board, rules::RED, dice,
                             botOut["response"]["x0"].asInt(), botOut["response"]["y0"].asInt(),
                             botOut["response"]["x1"].asInt(), botOut["response"]["y1"].asInt()),
           "bot medium move legal");
    expect(botOut["info"]["depth"].asInt() == 3, "bot medium depth 3");

    Json::Value botBad(Json::objectValue);
    botOut = runBot(botBad);
    expect(botOut.isMember("error"), "bot rejects bad input");
    Json::Value botBadMove(Json::objectValue);
    botBadMove["request"]["phase"] = "move";
    botBadMove["request"]["color"] = 0;
    botBadMove["request"]["dice"] = 0;
    botOut = runBot(botBadMove);
    expect(botOut.isMember("error"), "bot rejects bad move request");

    // 合法走子后的裁判请求
    Json::Value moveFrame(Json::objectValue);
    moveFrame["0"]["response"]["x0"] = x0;
    moveFrame["0"]["response"]["y0"] = y0;
    moveFrame["0"]["response"]["x1"] = x1;
    moveFrame["0"]["response"]["y1"] = y1;
    log.append(moveFrame);
    judgeInput["log"] = log;
    frame = runJudge(judgeInput);
    expect(getString(frame, "command") == "request", "judge after legal move request");
    expect(frame["display"]["x0"].asInt() == x0 && frame["display"]["x1"].asInt() == x1, "judge display move");
    expect(frame["content"]["1"]["phase"].asString() == "move" &&
           frame["content"]["1"]["color"].asInt() == 1, "judge next blue request");

    // 非法着法：最新帧判负
    Json::Value badLog = log;
    Json::Value badMoveEntry(Json::objectValue);
    badMoveEntry["0"]["response"]["x0"] = 0;
    badMoveEntry["0"]["response"]["y0"] = 0;
    badMoveEntry["0"]["response"]["x1"] = 0;
    badMoveEntry["0"]["response"]["y1"] = 0;
    // badLog currently even size (4); append response frame after adding judge request? Build fresh:
    Json::Value badCase(Json::arrayValue);
    badCase.append(entry);        // J0
    badCase.append(layoutFrame);  // P1
    badCase.append(initEntry);    // J2
    badCase.append(badMoveEntry); // P3 invalid
    judgeInput["log"] = badCase;
    frame = runJudge(judgeInput);
    expect(getString(frame, "command") == "finish", "judge invalid move finish");
    expect(getString(frame["display"], "err") == "INVALIDMOVE", "judge invalid move err");
    expect(frame["display"]["winner"].asInt() == 1, "judge invalid move winner blue");

    // 非最新非法输入：返回 error
    Json::Value corrupt(Json::arrayValue);
    corrupt.append(entry);
    corrupt.append(layoutFrame);
    corrupt.append(initEntry);
    Json::Value badResp(Json::objectValue);
    badResp["0"] = Json::Value(Json::objectValue);
    corrupt.append(badResp);
    corrupt.append(Json::Value(Json::objectValue));
    judgeInput["log"] = corrupt;
    frame = runJudge(judgeInput);
    expect(getString(frame, "command") == "error", "judge corrupted log error");

    // 不完整长度
    Json::Value shortLog(Json::arrayValue);
    shortLog.append(entry);
    shortLog.append(layoutFrame);
    shortLog.append(initEntry);
    judgeInput["log"] = shortLog;
    frame = runJudge(judgeInput);
    expect(getString(frame, "command") == "error", "judge odd length error");
}

// ---------------- 引擎测试 ----------------
// 测试游戏引擎：玩家对战、人机对战、悔棋、存读档、机器人自对弈与回放
static void testEngine()
{
    string err;
    string tempDir = exeDirectory() + "/selftest_tmp";
    // ---- 玩家对战 ----
    GameEngine pvp;
    GameConfig cfg;
    cfg.pve = false;
    cfg.players[0] = PlayerConfig{ PlayerType::Human, "hard" };
    cfg.players[1] = PlayerConfig{ PlayerType::Human, "hard" };
    expect(pvp.startNewGame(cfg, err), "pvp start");
    auto s = pvp.snapshot();
    expect(s.phase == Phase::Layout && s.waitingLayout && s.layoutColor == 0, "pvp waits red layout");
    expect(!s.canUndo, "pvp cannot undo layout");
    // 非法颜色顺序
    expect(!pvp.submitHumanLayoutCode(1, 566, err), "pvp rejects wrong layout order");
    expect(pvp.submitHumanLayoutCode(0, 153, err), "pvp red layout submit");
    s = pvp.snapshot();
    expect(s.phase == Phase::Layout && s.layoutColor == 1, "pvp waits blue layout");
    // 布局中途存档/读档，验证 pendingLayout 恢复
    string pendingPath = tempDir + "/pending.json";
    expect(pvp.saveToFile(pendingPath, err), "save pending layout");
    GameEngine pvpRestored;
    expect(pvpRestored.loadFromFile(pendingPath, err), "load pending layout");
    auto sp = pvpRestored.snapshot();
    expect(sp.phase == Phase::Layout && sp.layoutColor == 1 && sp.waitingLayout, "pending layout restored");
    pvp = pvpRestored;
    expect(pvp.submitHumanLayoutCode(1, 566, err), "pvp blue layout submit");
    s = pvp.snapshot();
    expect(s.phase == Phase::Moving && s.turnColor == 0 && s.dice >= 1 && s.dice <= 6, "pvp red first turn");
    expect(s.allowedNumbers.size() >= 1, "pvp allowed numbers present");
    expect(!s.canUndo, "pvp first turn cannot undo");

    auto redMoves = rules::legalMoves(s.board, 0, s.dice);
    expect(!redMoves.empty(), "pvp red legal moves");
    // 非法人类着法不改变状态
    rules::Move illegal{ 0, 0, 0, 0 };
    int8_t beforeBoard[5][5];
    memcpy(beforeBoard, s.board, sizeof(beforeBoard));
    expect(!pvp.submitHumanMove(0, illegal, err), "pvp rejects illegal move");
    s = pvp.snapshot();
    expect(s.turnColor == 0 && memcmp(beforeBoard, s.board, sizeof(beforeBoard)) == 0, "pvp state unchanged after illegal");
    expect(pvp.submitHumanMove(0, redMoves[0], err), "pvp red move");
    int firstDice = s.dice;
    s = pvp.snapshot();
    expect(s.phase == Phase::Moving && s.turnColor == 1 && s.canUndo, "pvp blue turn can undo");
    int blueDice = s.dice;
    int8_t blueBoard[5][5];
    memcpy(blueBoard, s.board, sizeof(blueBoard));
    auto blueMoves = rules::legalMoves(s.board, 1, s.dice);
    expect(!blueMoves.empty(), "pvp blue legal moves");
    expect(pvp.submitHumanMove(1, blueMoves[0], err), "pvp blue move");
    s = pvp.snapshot();
    expect(s.phase == Phase::Moving && s.turnColor == 0 && s.canUndo, "pvp red second turn can undo");
    expect(pvp.undo(err), "pvp undo blue move");
    s = pvp.snapshot();
    expect(s.phase == Phase::Moving && s.turnColor == 1 && s.dice == blueDice &&
           memcmp(blueBoard, s.board, sizeof(blueBoard)) == 0, "pvp undo restores blue turn");
    expect(pvp.undo(err), "pvp undo red move");
    s = pvp.snapshot();
    expect(s.phase == Phase::Moving && s.turnColor == 0 && s.dice == firstDice && !s.canUndo,
           "pvp undo restores first red turn");
    expect(!pvp.undo(err), "pvp undo disabled at first move");

    // ---- 人机对战与悔棋 ----
    GameEngine pve;
    GameConfig pveCfg;
    pveCfg.pve = true;
    pveCfg.players[0] = PlayerConfig{ PlayerType::Human, "hard" };
    pveCfg.players[1] = PlayerConfig{ PlayerType::Bot, "easy" };
    pveCfg.botRandomLayout = true;
    pveCfg.botSeed = 123;
    expect(pve.startNewGame(pveCfg, err), "pve start");
    s = pve.snapshot();
    expect(s.phase == Phase::Layout && s.layoutColor == 0, "pve waits human layout");
    expect(pve.submitHumanLayoutCode(0, 153, err), "pve human layout submit");
    s = pve.snapshot();
    expect(s.phase == Phase::Moving && s.turnColor == 0, "pve human red turn");
    expect(!s.canUndo, "pve no undo before first human move");
    int humanDice = s.dice;
    int8_t humanBoard[5][5];
    memcpy(humanBoard, s.board, sizeof(humanBoard));
    auto humanMoves = rules::legalMoves(s.board, 0, s.dice);
    expect(!humanMoves.empty(), "pve human moves");
    expect(pve.submitHumanMove(0, humanMoves[0], err), "pve human move");
    s = pve.snapshot();
    expect(s.phase == Phase::Moving && s.turnColor == 0 && pve.movesPlayed() == 2, "pve bot replied");
    expect(s.canUndo, "pve can undo after full round");
    expect(pve.undo(err), "pve undo");
    s = pve.snapshot();
    expect(s.phase == Phase::Moving && s.turnColor == 0 && s.dice == humanDice &&
           memcmp(humanBoard, s.board, sizeof(humanBoard)) == 0 && !s.canUndo,
           "pve undo restores previous human request");

    // 人机对局中盘存档/读档
    auto humanMoves2 = rules::legalMoves(s.board, 0, s.dice);
    expect(pve.submitHumanMove(0, humanMoves2[0], err), "pve second human move");
    auto sMid = pve.snapshot();
    string midPath = tempDir + "/pve_mid.json";
    expect(pve.saveToFile(midPath, err), "save pve midgame");
    GameEngine pveLoaded;
    expect(pveLoaded.loadFromFile(midPath, err), "load pve midgame");
    auto sLoaded = pveLoaded.snapshot();
    expect(sLoaded.phase == sMid.phase && sLoaded.turnColor == sMid.turnColor &&
           sLoaded.dice == sMid.dice && memcmp(sLoaded.board, sMid.board, sizeof(sMid.board)) == 0 &&
           pveLoaded.movesPlayed() == pve.movesPlayed() && sLoaded.canUndo == sMid.canUndo,
           "pve midgame snapshot matches after load");
    expect(pveLoaded.config().players[1].type == PlayerType::Bot &&
           pveLoaded.config().players[1].level == "easy" && pveLoaded.config().pve,
           "pve config restored");

    // ---- 双机器人模拟、存读档、回放 ----
    GameEngine sim;
    GameConfig simCfg;
    simCfg.pve = false;
    simCfg.players[0] = PlayerConfig{ PlayerType::Bot, "easy" };
    simCfg.players[1] = PlayerConfig{ PlayerType::Bot, "easy" };
    simCfg.botRandomLayout = true;
    simCfg.botSeed = 777;
    simCfg.maxMoves = 6;
    expect(sim.startNewGame(simCfg, err), "sim start");
    auto s1 = sim.snapshot();
    expect(s1.phase == Phase::Moving && sim.movesPlayed() == 6, "sim stops at move limit");

    string savePath = tempDir + "/roundtrip.json";
    expect(sim.saveToFile(savePath, err), "save bot-turn game");
    GameEngine loaded;
    expect(loaded.loadFromFile(savePath, err), "load bot-turn game resumes bots");
    expect(loaded.config().players[0].level == "easy" && loaded.config().botRandomLayout,
           "loaded config restored");
    auto s3 = loaded.snapshot();
    expect(s3.phase == Phase::Finished && loaded.movesPlayed() >= 6, "loaded game finishes");
    expect(s3.finishReason.find("电脑异常") == string::npos, "no computer abnormal in simulation");
    if (s3.phase == Phase::Finished) {
        ReplayData replay;
        expect(loaded.buildReplay(replay, err), "buildReplay finished game");
        expect(replay.frames.size() >= 2, "replay has frames");
        if (!replay.frames.empty() && s3.winner >= 0 && s3.winner <= 1)
            expect(replay.frames.back().winner == s3.winner, "replay final winner matches");
        // 回放初始帧红蓝各 6 子
        int redCount = rules::countPieces(replay.frames.front().board, rules::RED);
        int blueCount = rules::countPieces(replay.frames.front().board, rules::BLUE);
        expect(redCount == 6 && blueCount == 6, "replay initial board has 6 each");

        string finishedPath = tempDir + "/finished.json";
        expect(loaded.saveToFile(finishedPath, err), "save finished");
        GameEngine loadedFinished;
        expect(loadedFinished.loadFromFile(finishedPath, err), "load finished");
        auto s4 = loadedFinished.snapshot();
        expect(s4.phase == Phase::Finished && s4.winner == s3.winner, "finished snapshot matches");

        ReplayData fileReplay;
        expect(loadReplayFile(finishedPath, fileReplay, err), "loadReplayFile finished export");
        expect(fileReplay.frames.size() == replay.frames.size(), "file replay frame count matches");
        if (!fileReplay.frames.empty() && !replay.frames.empty()) {
            expect(memcmp(fileReplay.frames.front().board, replay.frames.front().board,
                       sizeof(replay.frames.front().board)) == 0,
                   "file replay initial board matches");
            expect(fileReplay.frames.back().winner == replay.frames.back().winner,
                   "file replay winner matches");
        }
        ReplayData midReplay;
        expect(loadReplayFile(savePath, midReplay, err), "loadReplayFile midgame save");
        expect(midReplay.frames.size() >= 2, "midgame replay has frames");
    }

    // 清理临时目录
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::u8path(tempDir), ec);
}

// 依次运行全部自测用例，并打印通过/失败的统计结果
static void runSelfTest()
{
    testRules();
    testJudgeAndBot();
    testEngine();
    cout << "selftest: " << (gChecks - gFailures) << "/" << gChecks << " checks passed";
    if (gFailures > 0) cout << " (" << gFailures << " failed)";
    cout << "\n";
    if (gFailures == 0) cout << "ALL PASS\n";
}

// ---------------- 无界面模拟 ----------------
// 无界面机器人自对弈：解析命令行参数、启动引擎、逐步打印着法与结果，返回进程退出码
static int runSimulate(int argc, char* argv[])
{
    if (argc < 4) {
        cout << "用法: EinsteinGo --simulate <红方级别> <蓝方级别> [--max-moves N] [--random-layout] [--seed S]\n";
        return 2;
    }
    string redLevel = argv[2];
    string blueLevel = argv[3];
    // 判断难度字符串是否为 easy / medium / hard 之一
    auto validLevel = [](const string& level) {
        return level == "easy" || level == "medium" || level == "hard";
    };
    if (!validLevel(redLevel) || !validLevel(blueLevel)) {
        cout << "级别必须是 easy / medium / hard\n";
        return 2;
    }
    int maxMoves = -1;
    bool randomLayout = false;
    long long seed = -1;
    for (int i = 4; i < argc; ++i) {
        string arg = argv[i];
        if (arg == "--max-moves" && i + 1 < argc) {
            maxMoves = atoi(argv[++i]);
        } else if (arg == "--random-layout") {
            randomLayout = true;
        } else if (arg == "--seed" && i + 1 < argc) {
            seed = atoll(argv[++i]);
        } else {
            cout << "未知参数: " << arg << "\n";
            return 2;
        }
    }

    GameConfig cfg;
    cfg.pve = false;
    cfg.players[0] = PlayerConfig{ PlayerType::Bot, redLevel };
    cfg.players[1] = PlayerConfig{ PlayerType::Bot, blueLevel };
    cfg.botRandomLayout = randomLayout;
    cfg.botSeed = seed;
    cfg.maxMoves = maxMoves;

    GameEngine engine;
    string err;
    auto startTime = chrono::steady_clock::now();
    cout << "模拟开始：红方(" << redLevel << ") vs 蓝方(" << blueLevel << ")"
         << (randomLayout ? " [随机布局]" : " [固定布局]")
         << (seed >= 0 ? " seed=" + to_string(seed) : "") << "\n";
    if (!engine.startNewGame(cfg, err)) {
        cout << "模拟失败：" << err << "\n";
        return 1;
    }
    auto elapsed = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - startTime).count();

    // 从 log 中打印每步
    const Json::Value& log = engine.rawLog();
    bool hasErr = false;
    for (Json::ArrayIndex i = 2; i < log.size(); i += 2) {
        const Json::Value& frame = log[i]["output"];
        if (!frame.isObject()) continue;
        const Json::Value& display = frame["display"];
        if (display.isObject() && display["action"].isString() &&
            display["action"].asString() == "INIT") {
            int redPerm[6] = { 0, 0, 0, 0, 0, 0 };
            int bluePerm[6] = { 0, 0, 0, 0, 0, 0 };
            for (int k = 0; k < 6 && k < (int)display["red_layout"].size(); ++k)
                redPerm[k] = display["red_layout"][k].asInt();
            for (int k = 0; k < 6 && k < (int)display["blue_layout"].size(); ++k)
                bluePerm[k] = display["blue_layout"][k].asInt();
            cout << "初始布局：红方 code=" << rules::encodeLayout(redPerm)
                 << "，蓝方 code=" << rules::encodeLayout(bluePerm) << "\n";
        }
        if (display.isObject() && display["x0"].isInt()) {
            int turn = display["turn"].asInt();
            int color = display["color"].asInt();
            int dice = display["dice"].asInt();
            int x0 = display["x0"].asInt(), y0 = display["y0"].asInt();
            int x1 = display["x1"].asInt(), y1 = display["y1"].asInt();
            int piece = 0;
            if (display["board"].isArray() && display["board"].size() == 5 &&
                display["board"][x1].isArray() && display["board"][x1].size() == 5)
                piece = display["board"][x1][y1].asInt();
            cout << "第 " << (turn + 1) << " 步  " << (color == 0 ? "红方" : "蓝方")
                 << " " << rules::numberOf(piece) << " 号 (" << x0 << "," << y0 << ")->("
                 << x1 << "," << y1 << ")  骰子=" << dice;
            if (display["err"].isString() && !display["err"].asString().empty()) {
                cout << "  ERR=" << display["err"].asString();
                hasErr = true;
            }
            cout << "\n";
        } else if (display.isObject() && display["err"].isString() && !display["err"].asString().empty()) {
            cout << "裁判错误：" << display["err"].asString() << "\n";
            hasErr = true;
        }
    }

    auto snapshot = engine.snapshot();
    cout << "结果：" << snapshot.statusText << "\n";
    cout << "总步数：" << engine.movesPlayed() << "，耗时：" << elapsed << " ms\n";
    if (snapshot.phase != Phase::Finished) {
        cout << "达到最大步数限制，未分胜负\n";
        return 0;
    }
    if (hasErr || snapshot.finishReason.find("电脑异常") != string::npos) return 1;
    return 0;
}

// 程序入口：设置控制台编码，解析命令行（自测/模拟/帮助），无参数时启动图形界面
int main(int argc, char* argv[])
{
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    if (argc >= 2) {
        string command = argv[1];
        if (command == "--selftest") {
            runSelfTest();
            return gFailures == 0 ? 0 : 1;
        }
        if (command == "--simulate") {
            return runSimulate(argc, argv);
        }
        if (command == "--help" || command == "-h") {
            cout << "EinsteinGo 用法：\n"
                 << "  EinsteinGo                                   启动图形界面\n"
                 << "  EinsteinGo --selftest                        运行规则/裁判/机器人/引擎自测\n"
                 << "  EinsteinGo --simulate <红方级别> <蓝方级别>  无界面机器人自对弈\n"
                 << "      可选: --max-moves N  --random-layout  --seed S\n";
            return 0;
        }
        cout << "未知参数: " << command << "\n";
        return 2;
    }

    return runUi();
}
