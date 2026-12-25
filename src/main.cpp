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

// 程序入口：设置控制台编码，解析命令行（自测/模拟/帮助），无参数时启动图形界面
int main(int argc, char *argv[]) {
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);

  if (argc >= 2) {
    string command = argv[1];
    cout << "未知参数: " << command << "\n";
    return 2;
  }

  return runUi();
}
