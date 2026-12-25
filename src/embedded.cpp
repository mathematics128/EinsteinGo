// ===== 1. 预包含清单：judge.cpp / bot.cpp 里出现的所有 #include 都要抄到这里 =====
#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <vector>

#include "embedded.h" // 内部会包含 jsoncpp/json.h（声明部分；实现由 thirdparty/jsoncpp.cpp 编译）
#include "rules.h"    // judge.cpp 与 bot.cpp 共用的规则实现

// ===== 2. 用命名空间隔离两个原文件，再 include =====
namespace judge_impl
{
#include "judge.cpp"
} // namespace judge_impl

namespace bot_impl
{
#include "bot.cpp"
} // namespace bot_impl

// ===== 3. 对外出口：把两个内部函数包装成普通函数 =====
Json::Value runJudge(const Json::Value &input)
{
    return judge_impl::judgeProcess(input);
}

Json::Value runBot(const Json::Value &input)
{
    return bot_impl::botProcess(input);
}
