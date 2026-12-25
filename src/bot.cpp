#include <iostream>
#include <string>
#include <vector>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <algorithm>
#include <random>
#include "rules.h"
#include "../thirdparty/jsoncpp/json.h"
using namespace std;
using namespace rules;

// 爱因斯坦棋测试 Bot。
// 首回合响应双方同时布局请求；走子回合直接读取裁判附带的完整棋盘、颜色和骰子。
// Bot 无需猜测玩家身份，也无需自行重放历史。

struct State
{
    int8_t board[N][N];
};

struct ScoredMove
{
    int x0;
    int y0;
    int x1;
    int y1;
    double score;
};

// 从 json value 对象 request 中读取棋盘局面
void readBoard(const Json::Value &request, State &state)
{
    const Json::Value &source = request["board"];
    for (int row = 0; row < N; ++row)
        for (int col = 0; col < N; ++col) state.board[row][col] = (int8_t)source[row][col].asInt();
}

// 返回 color 方每个子可走的机会数作为 array
array<int, 7> chancesToGo(int color, const int8_t foundPiece[2][7])
{
    array<int, 7> result = {};

    for (int dice = 1; dice <= 6; ++dice) {
        int out[2];
        int count = rules::selectAllowedNumbers(foundPiece[color], dice, out);
        for (int i = 0; i < count; ++i) ++result[out[i]];
    }

    return result;
}

// 返回作为 color 方 row,col 位置逃离 rowOppo,colOppo 控制的最短距离
int stepsToEscape(int color, int row, int col, int rowOppo, int colOppo)
{
    int dr = color == RED ? rowOppo - row : row - rowOppo;
    int dc = color == RED ? colOppo - col : col - colOppo;
    if (dr < 0 || dc < 0) return 0;
    if (dr == dc) return dr;
    return min(dr, dc) + 1;
}

// 返回作为 color 方 row,col 位置距离终点的切比雪夫距离
int distanceToGoal(int color, int row, int col)
{
    if (color == RED) return max(N - 1 - row, N - 1 - col);
    return max(row, col);
}

// 计算 color 方各棋子距终点距离的评分
array<double, 7> distanceScore(int color, const int8_t foundPiece[2][7], array<int, 7> chances)
{
    array<double, 7> scores = {};
    // array<int, 7> chances = chancesToGo(color, foundPiece);
    int row, col;
    static constexpr double D2SCORE[5] = { 100, 1, 0.4, 0.14, 0.08 };

    for (int number = 1; number <= 6; ++number) {
        if (!foundPiece[color][number]) continue;
        row = (foundPiece[color][number] - 1) / N;
        col = (foundPiece[color][number] - 1) % N;
        int distance = distanceToGoal(color, row, col);
        scores[number] = chances[number] * D2SCORE[distance];
    }

    return scores;
}

// 计算局面在 color 方的 oppo 方视角中的评分
double totalScore(int color, const int8_t positions[2][7], const int8_t count[2], const array<double, 4> &weights,
                  bool oppo)
{
    int opponent = color == RED ? BLUE : RED;
    if (oppo) {
        int tmp = color;
        color = opponent;
        opponent = tmp;
    }
    static constexpr double S2SCORE[5] = { 2., 1., .35, .16, .08 };

    array<int, 7> chances = chancesToGo(color, positions);
    array<int, 7> chancesOppo = chancesToGo(opponent, positions);
    array<double, 7> values = distanceScore(color, positions, chances);
    array<double, 7> valuesOppo = distanceScore(opponent, positions, chancesOppo);

    double score = weights[0] * accumulate(values.begin() + 1, values.end(), 0.0);
    score -= weights[1] * accumulate(valuesOppo.begin() + 1, valuesOppo.end(), 0.0);

    double scoreDominating = 0, scoreDominated = 0;
    int row, col, rowOppo, colOppo;
    for (int number = 1; number <= 6; ++number) {
        if (!positions[color][number]) continue;

        row = (positions[color][number] - 1) / N;
        col = (positions[color][number] - 1) % N;
        for (int numberOppo = 1; numberOppo <= 6; ++numberOppo) {
            if (!positions[opponent][numberOppo]) continue;

            rowOppo = (positions[opponent][numberOppo] - 1) / N;
            colOppo = (positions[opponent][numberOppo] - 1) % N;
            int steps = stepsToEscape(opponent, rowOppo, colOppo, row, col);
            if (!steps) continue;

            scoreDominating += chances[number] * valuesOppo[numberOppo] * S2SCORE[steps];
            scoreDominated += chancesOppo[numberOppo] * values[number] * S2SCORE[steps];
        }
    }
    score += weights[2] * scoreDominating;
    score -= weights[3] * scoreDominated;

    score += count[color] - count[opponent];

    return score;
}

// 在搜索局面中按编号与方向走子并返回是否成功
bool applySearchMove(State &state, int color, int dice, int number, int direction, const int8_t positions[2][7])
{
    int rowSteps[3], colSteps[3];
    rules::directions(color, rowSteps, colSteps);

    int row = (positions[color][number] - 1) / N;
    int col = (positions[color][number] - 1) % N;
    int rowNext = row + rowSteps[direction];
    int colNext = col + colSteps[direction];
    return rules::applyMove(state.board, color, dice, row, col, rowNext, colNext);
}

// 递归 expectimax 搜索并返回最佳策略
ScoredMove searchExpectimax(const State &state, int color, int depth, bool oppo)
{
    int opposite = color == RED ? BLUE : RED;
    int targetCoord = color == RED ? (N - 1) : 0;
    int targetCoordOppo = opposite == RED ? (N - 1) : 0;
    int8_t positions[2][7] = {};
    int8_t count[2] = {};
    for (int8_t i = 0; i < N * N; ++i) {
        if (state.board[i / N][i % N] == EMPTY) continue;
        int8_t piece = state.board[i / N][i % N];
        positions[colorOf(piece)][numberOf(piece)] = i + 1;
        count[colorOf(piece)] += 1;
    }

    const double MATE = 10000. + depth;
    if (colorOf(state.board[targetCoord][targetCoord]) == color || count[opposite] == 0)
        return ScoredMove{ -1, -1, -1, -1, (oppo ? -MATE : MATE) };
    if (colorOf(state.board[targetCoordOppo][targetCoordOppo]) == opposite || count[color] == 0)
        return ScoredMove{ -1, -1, -1, -1, (oppo ? MATE : -MATE) };

    array<double, 4> weights = { 10., 8., 2.5, 1.25 };
    if (depth == 0) return ScoredMove{ -1, -1, -1, -1, totalScore(color, positions, count, weights, oppo) };

    double expectation = 0;
    for (int dice = 1; dice <= 6; ++dice) {
        double bestScore = oppo ? 1.e9 : -1.e9;
        array<int, 2> numbersAllowed = {};
        int allowedCount = rules::selectAllowedNumbers(positions[color], dice, numbersAllowed.data());
        for (int i = 0; i < allowedCount; ++i) {
            int number = numbersAllowed[i];
            for (int direction = 0; direction < 3; ++direction) {
                State child = state;
                if (applySearchMove(child, color, dice, number, direction, positions)) {
                    ScoredMove moveNext = searchExpectimax(child, opposite, depth - 1, !oppo);
                    if (!oppo && bestScore < moveNext.score) {
                        bestScore = moveNext.score;
                    }
                    if (oppo && bestScore > moveNext.score) {
                        bestScore = moveNext.score;
                    }
                }
            }
        }
        expectation += bestScore;
    }
    expectation /= 6;
    return ScoredMove{ -1, -1, -1, -1, expectation };
}

Json::Value botProcess(const Json::Value &input)
{
    const Json::Value &request = input["request"];
    const Json::Value &options = input["options"];

    string level = options["level"].asString();
    int depth = level == "easy" ? 1 : (level == "medium" ? 3 : 5);

    random_device rd;
    unsigned seed = rd();
    seed ^= (unsigned)chrono::steady_clock::now().time_since_epoch().count();
    mt19937 rng(seed);

    string phase = request["phase"].asString();
    int color = request["color"].asInt();

    // 布局请求
    if (phase == "layout") {
        int code;
        if (options["layout"].asString() == "random") {
            int permutation[6] = { 1, 2, 3, 4, 5, 6 };
            shuffle(permutation, permutation + 6, rng);
            code = rules::encodeLayout(permutation);
        }
        else {
            code = color == RED ? 153 : 566;
        }
        Json::Value output(Json::objectValue);
        output["response"]["code"] = code;
        return output;
    }

    int dice = request["dice"].asInt();
    State state;
    readBoard(request, state);

    int opposite = color == RED ? BLUE : RED;
    int rowSteps[3], colSteps[3];
    rules::directions(color, rowSteps, colSteps);

    // 枚举根节点所有合法着法，对每个子局面做搜索并记录评分
    vector<ScoredMove> rootMoves;
    vector<int> rootNumbers = rules::allowedNumbers(state.board, color, dice);
    for (int number : rootNumbers) {
        int row = -1, col = -1;
        rules::findPiece(state.board, color, number, row, col);
        for (int direction = 0; direction < 3; ++direction) {
            int rowNext = row + rowSteps[direction];
            int colNext = col + colSteps[direction];
            State child = state;
            if (!rules::applyMove(child.board, color, dice, row, col, rowNext, colNext)) continue;
            ScoredMove next = searchExpectimax(child, opposite, depth - 1, true);
            rootMoves.push_back(ScoredMove{ row, col, rowNext, colNext, next.score });
        }
    }

    double bestScore = rootMoves[0].score;
    for (const ScoredMove &m : rootMoves)
        if (m.score > bestScore) bestScore = m.score;

    double randomChance = 0.0;
    if (level == "easy") randomChance = 0.35;
    else if (level == "medium") randomChance = 0.05;

    int pickedIndex = 0;
    bool pickedRandom = false;
    uniform_real_distribution<double> unit(0.0, 1.0);
    if (randomChance > 0.0 && unit(rng) < randomChance) {
        uniform_int_distribution<int> pick(0, (int)rootMoves.size() - 1);
        pickedIndex = pick(rng);
        pickedRandom = true;
    }
    if (!pickedRandom) {
        vector<int> bestIndices;
        for (int i = 0; i < (int)rootMoves.size(); ++i)
            if (rootMoves[i].score >= bestScore - 1e-9) bestIndices.push_back(i);
        uniform_int_distribution<int> pick(0, (int)bestIndices.size() - 1);
        pickedIndex = bestIndices[pick(rng)];
    }
    ScoredMove chosen = rootMoves[pickedIndex];

    Json::Value output(Json::objectValue);
    output["response"]["x0"] = chosen.x0;
    output["response"]["y0"] = chosen.y0;
    output["response"]["x1"] = chosen.x1;
    output["response"]["y1"] = chosen.y1;
    return output;
}
