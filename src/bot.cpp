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

// 爱因斯坦棋测试 Bot。
// 首回合响应双方同时布局请求；走子回合直接读取裁判附带的完整棋盘、颜色和骰子。
// Bot 无需猜测玩家身份，也无需自行重放历史。

const int N = 5;
const int RED = 0;
const int BLUE = 1;
const int EMPTY = 0;

// int board[N][N];

struct State {
    int8_t board[N][N];
};

struct Move {
    int x0;
    int y0;
    int x1;
    int y1;
    double score;
};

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

// 从 json value 对象 request 中读取棋盘局面并返回是否读取成功（改变board）
bool readBoard(const Json::Value& request, State& state)
{
    const Json::Value& source = request["board"];
    if (!source.isArray() || source.size() != N) return false;
    for (int row = 0; row < N; ++row) {
        if (!source[row].isArray() || source[row].size() != N) return false;
        for (int col = 0; col < N; ++col) {
            if (!source[row][col].isInt()) return false;
            state.board[row][col] = source[row][col].asInt();
        }
    }
    return true;
}

/*--------------------------------------------*/
// 以下两个函数将被弃用

// 遍历找到 color 方 number 字的坐标并读入 row,col ，并返回是否成功找到
//bool findPiece(int color, int number, int& row, int& col, const State& state)
//{
//    for (int currentRow = 0; currentRow < N; ++currentRow)
//        for (int currentCol = 0; currentCol < N; ++currentCol) {
//            int piece = state.board[currentRow][currentCol];
//            if (piece != EMPTY && colorOf(piece) == color && numberOf(piece) == number) {
//                row = currentRow;
//                col = currentCol;
//                return true;
//            }
//        }
//    return false;
//}

// 返回 color 方剩余子数
//int countPieces(int color, const State& state)
//{
//    int count = 0;
//    for (int row = 0; row < N; ++row)
//        for (int col = 0; col < N; ++col)
//            if (state.board[row][col] != EMPTY && colorOf(state.board[row][col]) == color)
//                ++count;
//    return count;
//}

/*--------------------------------------------*/

// 返回摇到 dice 时 color 可走的所有子作为 array
array<int, 2> allowedNumbers(int color, int dice, const int8_t foundPiece[2][7])
{
    array<int, 2> result = {};

    if (foundPiece[color][dice]) {
        result[0] = dice;
        return result;
    }

    for (int number = dice - 1; number >= 1; --number)
        if (foundPiece[color][number]) {
            result[0] = number;
            break;
        }
    for (int number = dice + 1; number <= 6; ++number)
        if (foundPiece[color][number]) {
            result[1] = number;
            break;
        }
    return result;
}

// 返回 color 方每个子可走的机会数作为 array
array<int, 7> chancesToGo(int color, const int8_t foundPiece[2][7])
{
    array<int, 7> result = {};

    for (int dice = 1; dice <= 6; ++dice) {
        if (foundPiece[color][dice]) {
            ++result[dice];
            continue;
        }

        for (int number = dice - 1; number >= 1; --number)
            if (foundPiece[color][number]) {
                ++result[number];
                break;
            }
        for (int number = dice + 1; number <= 6; ++number)
            if (foundPiece[color][number]) {
                ++result[number];
                break;
            }
    }

    return result;
}

// 按照 color 阵营将可行的位移向量写入 rowSteps 与 colSteps
void directions(int color, int rowSteps[3], int colSteps[3])
{
    if (color == RED) {
        rowSteps[0] = 0; colSteps[0] = 1;
        rowSteps[1] = 1; colSteps[1] = 0;
        rowSteps[2] = 1; colSteps[2] = 1;
    }
    else {
        rowSteps[0] = 0; colSteps[0] = -1;
        rowSteps[1] = -1; colSteps[1] = 0;
        rowSteps[2] = -1; colSteps[2] = -1;
    }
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
double totalScore(int color, const int8_t positions[2][7], const int8_t count[2], const array<double, 4>& weights, bool oppo)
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

// 对 state 应用走子并返回是否成功
bool applyMove(State& state, int color, int number, int direction, const int8_t positions[2][7])
{
    int row, col, rowNext, colNext;
    int rowSteps[3], colSteps[3];
    directions(color, rowSteps, colSteps);

    row = (positions[color][number] - 1) / N;
    col = (positions[color][number] - 1) % N;
    rowNext = row + rowSteps[direction];
    colNext = col + colSteps[direction];
    
    if (!inBoard(row, col) || !inBoard(rowNext, colNext)) return false;
    int piece = state.board[row][col];

    state.board[row][col] = EMPTY;
    state.board[rowNext][colNext] = piece;
    return true;
}

// 递归 expectimax 搜索并返回最佳策略
Move searchExpectimax(const State& state, int color, int diceGiven, int depth, bool oppo)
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
        return Move{ -1, -1, -1, -1, (oppo ? -MATE : MATE) };
    if (colorOf(state.board[targetCoordOppo][targetCoordOppo]) == opposite || count[color] == 0)
        return Move{ -1, -1, -1, -1, (oppo ? MATE : -MATE)};

    array<double, 4> weights = {10., 8., 2.5, 1.25};
    if (depth == 0)
        return Move{ -1, -1, -1, -1, totalScore(color, positions, count, weights, oppo) };

    if (diceGiven) {
        double bestScore = -1.e9;
        int bestNumber = 0, bestDirection = 0;
        array<int, 2> numbersAllowed = allowedNumbers(color, diceGiven, positions);
        for (int number : numbersAllowed) {
            if (!number) continue;
            for (int direction = 0; direction < 3; ++direction) {
                State child = state;
                if (applyMove(child, color, number, direction, positions)) {
                    Move moveNext = searchExpectimax(child, opposite, 0, depth - 1, !oppo);
                    if (bestScore < moveNext.score) {
                        bestScore = moveNext.score;
                        bestNumber = number;
                        bestDirection = direction;
                    }
                }
            }
        }
        int row, col, rowNext, colNext;
        int rowSteps[3], colSteps[3];
        directions(color, rowSteps, colSteps);

        row = (positions[color][bestNumber] - 1) / N;
        col = (positions[color][bestNumber] - 1) % N;
        rowNext = row + rowSteps[bestDirection];
        colNext = col + colSteps[bestDirection];
        return Move{ row, col, rowNext, colNext, bestScore};
    }

    double expectation = 0;
    for (int dice = 1; dice <= 6; ++dice) {
        double bestScore = oppo ? 1.e9 : -1.e9;
        array<int, 2> numbersAllowed = allowedNumbers(color, dice, positions);
        for (int number : numbersAllowed) {
            if (!number) continue;
            for (int direction = 0; direction < 3; ++direction) {
                State child = state;
                if (applyMove(child, color, number, direction, positions)) {
                    Move moveNext = searchExpectimax(child, opposite, 0, depth - 1, !oppo);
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
    return Move{ -1, -1, -1, -1, expectation };
}

Json::Value botError(const string& message)
{
    Json::Value out(Json::objectValue);
    out["error"] = message;
    return out;
}

unsigned botSeed(const Json::Value& options, bool& hasSeed)
{
    hasSeed = options.isObject() && options.isMember("seed") && options["seed"].isIntegral();
    if (hasSeed) return options["seed"].asUInt();
    random_device rd;
    unsigned seed = rd();
    seed ^= (unsigned)chrono::steady_clock::now().time_since_epoch().count();
    return seed;
}

Json::Value botProcess(const Json::Value& input)
{
    const auto startTime = chrono::steady_clock::now();

    if (!input.isObject() || !input["request"].isObject())
        return botError("bad request");
    const Json::Value& request = input["request"];
    const Json::Value& options = input["options"];

    string level = "hard";
    if (options.isObject() && options["level"].isString()) {
        string candidate = options["level"].asString();
        if (candidate == "easy" || candidate == "medium" || candidate == "hard")
            level = candidate;
    }
    int depth = level == "easy" ? 1 : (level == "medium" ? 3 : 5);

    bool hasSeed = false;
    unsigned seed = botSeed(options, hasSeed);
    mt19937 rng(seed);

    if (!request["phase"].isString() || !request["color"].isInt())
        return botError("bad request");
    string phase = request["phase"].asString();
    int color = request["color"].asInt();

    // 布局请求
    if (phase == "layout") {
        if (color != RED && color != BLUE)
            return botError("bad layout request");
        string layoutMode = "fixed";
        if (options.isObject() && options["layout"].isString())
            layoutMode = options["layout"].asString();
        int code;
        if (layoutMode == "random") {
            int permutation[6] = { 1, 2, 3, 4, 5, 6 };
            shuffle(permutation, permutation + 6, rng);
            code = rules::encodeLayout(permutation);
        } else {
            code = color == RED ? 153 : 566;
        }
        Json::Value output(Json::objectValue);
        output["response"]["code"] = code;
        output["info"]["level"] = level;
        output["info"]["layout"] = layoutMode;
        output["info"]["elapsed_ms"] = (int)chrono::duration_cast<chrono::milliseconds>(
            chrono::steady_clock::now() - startTime).count();
        return output;
    }

    if (phase != "move")
        return botError("bad request");

    int dice = request["dice"].isInt() ? request["dice"].asInt() : 0;
    State state;
    if ((color != RED && color != BLUE) || dice < 1 || dice > 6 || !readBoard(request, state))
        return botError("bad board");

    int opposite = color == RED ? BLUE : RED;
    int rowSteps[3], colSteps[3];
    directions(color, rowSteps, colSteps);

    // 枚举根节点所有合法着法，对每个子局面做搜索并记录评分
    vector<Move> rootMoves;
    vector<int> rootNumbers = rules::allowedNumbers(state.board, color, dice);
    for (int number : rootNumbers) {
        int row = -1, col = -1;
        if (!rules::findPiece(state.board, color, number, row, col)) continue;
        for (int direction = 0; direction < 3; ++direction) {
            int rowNext = row + rowSteps[direction];
            int colNext = col + colSteps[direction];
            if (!inBoard(rowNext, colNext)) continue;
            State child = state;
            int piece = child.board[row][col];
            child.board[row][col] = EMPTY;
            child.board[rowNext][colNext] = piece;
            Move next = searchExpectimax(child, opposite, 0, depth - 1, true);
            rootMoves.push_back(Move{ row, col, rowNext, colNext, next.score });
        }
    }
    if (rootMoves.empty())
        return botError("no legal move");

    double bestScore = rootMoves[0].score;
    for (const Move& m : rootMoves)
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
    Move chosen = rootMoves[pickedIndex];

    // 自检：若搜索返回的坐标不合法，则从合法着法中兜底
    if (!rules::isLegalMove(state.board, color, dice, chosen.x0, chosen.y0, chosen.x1, chosen.y1)) {
        vector<rules::Move> legal = rules::legalMoves(state.board, color, dice);
        if (legal.empty())
            return botError("no legal move");
        chosen.x0 = legal[0].x0;
        chosen.y0 = legal[0].y0;
        chosen.x1 = legal[0].x1;
        chosen.y1 = legal[0].y1;
        chosen.score = bestScore;
    }

    Json::Value output(Json::objectValue);
    output["response"]["x0"] = chosen.x0;
    output["response"]["y0"] = chosen.y0;
    output["response"]["x1"] = chosen.x1;
    output["response"]["y1"] = chosen.y1;
    output["info"]["level"] = level;
    output["info"]["depth"] = depth;
    output["info"]["elapsed_ms"] = (int)chrono::duration_cast<chrono::milliseconds>(
        chrono::steady_clock::now() - startTime).count();
    output["info"]["score"] = chosen.score;
    return output;
}
