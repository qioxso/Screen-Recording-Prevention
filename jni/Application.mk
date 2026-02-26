# 强制指定为 64 位架构 (现在的 Android 手机基本全是 64 位)
APP_ABI := arm64-v8a

# 指定目标 Android 版本为 15 (SDK 35)
APP_PLATFORM := android-35

# 强制使用现代 C++17 标准 (编译 AOSP 头文件必须用到)
APP_CPPFLAGS := -std=c++17 -Wno-multichar

# 使用静态链接的 C++ 标准库，方便独立运行，不需要推 libc++_shared.so 到手机
APP_STL := c++_static