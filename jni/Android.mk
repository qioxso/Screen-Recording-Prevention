LOCAL_PATH := $(call my-dir)

# ==========================================================
# 1. 声明 Android 15 的系统动态库 (预编译库)
# ==========================================================

include $(CLEAR_VARS)
LOCAL_MODULE := libgui
LOCAL_SRC_FILES := libs/libgui.so
include $(PREBUILT_SHARED_LIBRARY)

include $(CLEAR_VARS)
LOCAL_MODULE := libutils
LOCAL_SRC_FILES := libs/libutils.so
include $(PREBUILT_SHARED_LIBRARY)

include $(CLEAR_VARS)
LOCAL_MODULE := libui
LOCAL_SRC_FILES := libs/libui.so
include $(PREBUILT_SHARED_LIBRARY)

# ==========================================================
# 2. 编译我们的防截屏主程序
# ==========================================================

include $(CLEAR_VARS)
LOCAL_MODULE := imgui_overlay

# 包含头文件路径
LOCAL_C_INCLUDES := $(LOCAL_PATH)/imgui
					

# 收集所有的 cpp 文件 (注意 ImGui 需要把这几个核心 cpp 都加上)
LOCAL_SRC_FILES := main.cpp \
                   imgui/imgui.cpp \
                   imgui/imgui_draw.cpp \
                   imgui/imgui_tables.cpp \
                   imgui/imgui_widgets.cpp \
                   imgui/imgui_impl_opengl3.cpp \
				   imgui/imgui_demo.cpp

# 链接刚才声明的 Android 15 底层库
LOCAL_SHARED_LIBRARIES := libgui libutils libui

# 链接 NDK 自带的标准库 (OpenGL 和 Android 基础库)
LOCAL_LDLIBS := -lEGL -lGLESv3 -landroid -llog -ldl

# 🚨 极其关键的保命符：允许未定义的符号
# AOSP 头文件里经常会引用一些我们没导入的系统库(比如 libbinder)，
# 加上这行可以防止 NDK 链接器因为那些用不到的符号报错闪退。
LOCAL_ALLOW_UNDEFINED_SYMBOLS := true

# 编译为一个纯 Native 的可执行二进制文件
include $(BUILD_EXECUTABLE)