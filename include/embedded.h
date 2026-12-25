#pragma once

#include "jsoncpp/json.h"

// 裁判入口：input 形如 {"log": [...]}，返回一个裁判帧（command/display/content）
// 输入非法时返回 {"command":"error","error":"..."}
Json::Value runJudge(const Json::Value& input);

// 机器人入口：input 形如 {"request": {...}, "options": {...}}
// 成功返回 {"response": {...}, "info": {...}}；失败返回 {"error":"..."}
Json::Value runBot(const Json::Value& input);
