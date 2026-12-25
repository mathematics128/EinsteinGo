#pragma once

#include <cstdint>
#include <vector>

// 主程序与界面使用的纯规则工具；语义与 judge.cpp 保持一致，裁判仍是最终权威。
namespace rules {

inline constexpr int N = 5;
inline constexpr int RED = 0;
inline constexpr int BLUE = 1;
inline constexpr int EMPTY = 0;

inline constexpr int RED_REGION[6][2] = {
    { 0, 0 }, { 0, 1 }, { 0, 2 }, { 1, 0 }, { 1, 1 }, { 2, 0 }
};
inline constexpr int BLUE_REGION[6][2] = {
    { 4, 4 }, { 4, 3 }, { 4, 2 }, { 3, 4 }, { 3, 3 }, { 2, 4 }
};

struct Move {
    int x0 = -1;
    int y0 = -1;
    int x1 = -1;
    int y1 = -1;
};

inline bool inBoard(int r, int c)
{
    return r >= 0 && r < N && c >= 0 && c < N;
}

inline int colorOf(int piece)
{
    if (piece > 0) return RED;
    if (piece < 0) return BLUE;
    return -1;
}

inline int numberOf(int piece)
{
    return piece >= 0 ? piece : -piece;
}

inline bool decodeLayout(int code, int permutation[6])
{
    if (code < 0 || code >= 720) return false;
    const int factorial[6] = { 120, 24, 6, 2, 1, 1 };
    int available[6] = { 1, 2, 3, 4, 5, 6 };
    int count = 6;

    for (int index = 0; index < 6; ++index) {
        int selected = code / factorial[index];
        code %= factorial[index];
        if (selected < 0 || selected >= count) return false;
        permutation[index] = available[selected];
        for (int move = selected; move + 1 < count; ++move)
            available[move] = available[move + 1];
        --count;
    }
    return true;
}

inline int encodeLayout(const int permutation[6])
{
    const int factorial[6] = { 120, 24, 6, 2, 1, 1 };
    int available[6] = { 1, 2, 3, 4, 5, 6 };
    int count = 6;
    int code = 0;

    for (int index = 0; index < 6; ++index) {
        int selected = 0;
        while (selected < count && available[selected] != permutation[index]) ++selected;
        if (selected == count) return -1;
        code += selected * factorial[index];
        for (int move = selected; move + 1 < count; ++move)
            available[move] = available[move + 1];
        --count;
    }
    return code;
}

inline void placeLayout(int8_t board[N][N], int color, const int permutation[6])
{
    const int (*region)[2] = color == RED ? RED_REGION : BLUE_REGION;
    int sign = color == RED ? 1 : -1;
    for (int index = 0; index < 6; ++index)
        board[region[index][0]][region[index][1]] = (int8_t)(sign * permutation[index]);
}

inline void directions(int color, int rowSteps[3], int colSteps[3])
{
    if (color == RED) {
        rowSteps[0] = 0; colSteps[0] = 1;
        rowSteps[1] = 1; colSteps[1] = 0;
        rowSteps[2] = 1; colSteps[2] = 1;
    } else {
        rowSteps[0] = 0; colSteps[0] = -1;
        rowSteps[1] = -1; colSteps[1] = 0;
        rowSteps[2] = -1; colSteps[2] = -1;
    }
}

inline bool findPiece(const int8_t board[N][N], int color, int number, int& row, int& col)
{
    for (int r = 0; r < N; ++r)
        for (int c = 0; c < N; ++c) {
            int piece = board[r][c];
            if (piece != EMPTY && colorOf(piece) == color && numberOf(piece) == number) {
                row = r;
                col = c;
                return true;
            }
        }
    return false;
}

inline std::vector<int> allowedNumbers(const int8_t board[N][N], int color, int dice)
{
    std::vector<int> result;
    int row = -1, col = -1;
    if (findPiece(board, color, dice, row, col)) {
        result.push_back(dice);
        return result;
    }
    for (int number = dice - 1; number >= 1; --number)
        if (findPiece(board, color, number, row, col)) {
            result.push_back(number);
            break;
        }
    for (int number = dice + 1; number <= 6; ++number)
        if (findPiece(board, color, number, row, col)) {
            result.push_back(number);
            break;
        }
    return result;
}

inline bool numberAllowed(const int8_t board[N][N], int color, int dice, int number)
{
    std::vector<int> allowed = allowedNumbers(board, color, dice);
    for (int n : allowed)
        if (n == number) return true;
    return false;
}

inline bool isLegalMove(const int8_t board[N][N], int color, int dice,
                        int x0, int y0, int x1, int y1)
{
    if (!inBoard(x0, y0) || !inBoard(x1, y1)) return false;
    int piece = board[x0][y0];
    if (piece == EMPTY || colorOf(piece) != color) return false;
    if (!numberAllowed(board, color, dice, numberOf(piece))) return false;

    int rowStep = x1 - x0;
    int colStep = y1 - y0;
    if (color == RED) {
        return (rowStep == 0 && colStep == 1) ||
               (rowStep == 1 && colStep == 0) ||
               (rowStep == 1 && colStep == 1);
    }
    return (rowStep == 0 && colStep == -1) ||
           (rowStep == -1 && colStep == 0) ||
           (rowStep == -1 && colStep == -1);
}

inline bool applyMove(int8_t board[N][N], int color, int dice,
                      int x0, int y0, int x1, int y1)
{
    if (!isLegalMove(board, color, dice, x0, y0, x1, y1)) return false;
    int piece = board[x0][y0];
    board[x0][y0] = EMPTY;
    board[x1][y1] = (int8_t)piece; // 目标上的敌方或己方棋子均被吃掉
    return true;
}

inline int countPieces(const int8_t board[N][N], int color)
{
    int count = 0;
    for (int r = 0; r < N; ++r)
        for (int c = 0; c < N; ++c)
            if (board[r][c] != EMPTY && colorOf(board[r][c]) == color)
                ++count;
    return count;
}

inline bool hasWon(const int8_t board[N][N], int color)
{
    if (color == RED && board[N - 1][N - 1] > 0) return true;
    if (color == BLUE && board[0][0] < 0) return true;
    return countPieces(board, color == RED ? BLUE : RED) == 0;
}

inline std::vector<Move> legalMoves(const int8_t board[N][N], int color, int dice,
                                    int number = 0)
{
    std::vector<Move> result;
    std::vector<int> allowed = allowedNumbers(board, color, dice);
    if (number > 0) {
        bool ok = false;
        for (int n : allowed) if (n == number) { ok = true; break; }
        if (!ok) return result;
        allowed.assign(1, number);
    }

    int rowSteps[3], colSteps[3];
    directions(color, rowSteps, colSteps);
    for (int n : allowed) {
        int r = -1, c = -1;
        if (!findPiece(board, color, n, r, c)) continue;
        for (int d = 0; d < 3; ++d) {
            int nr = r + rowSteps[d];
            int nc = c + colSteps[d];
            if (inBoard(nr, nc))
                result.push_back(Move{ r, c, nr, nc });
        }
    }
    return result;
}

} // namespace rules
