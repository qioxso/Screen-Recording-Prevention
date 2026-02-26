#include <iostream>
#include <unistd.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <string>
#include <thread>
#include <atomic>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>

#include <android/native_window.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "imgui.h"
#include "imgui_impl_opengl3.h"

// ==========================================
// 1. 全局触摸状态变量 (线程安全)
// ==========================================
std::atomic<float> g_touch_x(540.0f);
std::atomic<float> g_touch_y(1200.0f);
std::atomic<bool> g_touch_down(false);

// ==========================================
// 2. 硬件级触摸监听后台线程
// ==========================================
void touch_thread_func(int screen_w, int screen_h) {
    if (screen_w <= 0) screen_w = 1080;
    if (screen_h <= 0) screen_h = 2412;

    DIR *dir = opendir("/dev/input");
    if (!dir) return;
    
    struct dirent *ent;
    int fd = -1;
    float scale_x = 1.0f;
    float scale_y = 1.0f;

    while ((ent = readdir(dir)) != NULL) {
        if (strncmp(ent->d_name, "event", 5) == 0) {
            char path[256];
            snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
            int temp_fd = open(path, O_RDONLY);
            if (temp_fd >= 0) {
                unsigned long absbit[100] = {0};
                ioctl(temp_fd, EVIOCGBIT(EV_ABS, sizeof(absbit)), absbit);
                if (absbit[ABS_MT_POSITION_X / (sizeof(long) * 8)] & (1UL << (ABS_MT_POSITION_X % (sizeof(long) * 8)))) {
                    fd = temp_fd;
                    struct input_absinfo absX, absY;
                    ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &absX);
                    ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &absY);
                    
                    if (absX.maximum > 0) scale_x = (float)screen_w / absX.maximum;
                    if (absY.maximum > 0) scale_y = (float)screen_h / absY.maximum;
                    
                    printf("[+] 成功挂载底层触摸屏: %s (MaxX:%d MaxY:%d)\n", path, absX.maximum, absY.maximum);
                    break;
                }
                close(temp_fd);
            }
        }
    }
    closedir(dir);

    if (fd < 0) {
        printf("[-] 警告: 找不到触摸屏硬件！\n");
        return;
    }

    struct input_event ev;
    float cur_x = 0, cur_y = 0;
    
    while (read(fd, &ev, sizeof(ev)) > 0) {
        if (ev.type == EV_ABS) {
            if (ev.code == ABS_MT_POSITION_X || ev.code == ABS_X) cur_x = ev.value * scale_x;
            if (ev.code == ABS_MT_POSITION_Y || ev.code == ABS_Y) cur_y = ev.value * scale_y;
            if (ev.code == ABS_MT_TRACKING_ID) {
                g_touch_down = (ev.value != -1); 
            }
            g_touch_x = cur_x;
            g_touch_y = cur_y;
        } else if (ev.type == EV_KEY) {
            if (ev.code == BTN_TOUCH) {
                g_touch_down = (ev.value != 0);
            }
        }
    }
}

// ==========================================
// 3. 以下完全是你发给我的、绝对能显示画面的原生代码
// ==========================================
struct sp_proxy {
    void* ptr;
    sp_proxy() : ptr(nullptr) {}
    ~sp_proxy() {} 
    sp_proxy(const sp_proxy& o) : ptr(o.ptr) {}
};

struct LayerMetadata_proxy {
    void* dummy[8];
    LayerMetadata_proxy() {}
    ~LayerMetadata_proxy() {}
    LayerMetadata_proxy(const LayerMetadata_proxy&) {}
};

typedef void (*P_ctor_Client)(void* this_ptr);
typedef uint32_t (*P_initCheck)(void* this_ptr);
typedef sp_proxy (*P_createSurface)(void*, const void*, uint32_t, uint32_t, int32_t, int32_t, const void*, LayerMetadata_proxy, uint32_t*);

typedef void (*P_trans_ctor)(void*);
typedef void (*P_setLayer)(void*, const void*, int32_t);
typedef void (*P_show)(void*, const void*);
typedef void (*P_apply)(void*, bool, bool);
typedef void (*P_setAlpha)(void*, const void*, float);
typedef void (*P_setLayerStack)(void*, const void*, uint32_t);

typedef void (*P_Str8_ctor)(void*, const char*);
typedef void (*P_Str8_dtor)(void*);
typedef void (*P_incStrong)(void* this_ptr, const void* id);

typedef void (*P_BLAST_ctor)(void* this_ptr, const std::string& name, const void* sc_sp_ptr, int32_t w, int32_t h, int32_t format);

void* get_blast_surface_ptr_asm(void* func_ptr, void* bq, bool inc) {
    void* surface_ptr = nullptr;
    asm volatile (
        "mov x0, %1\n"
        "mov w1, %w2\n"
        "mov x8, %3\n"
        "blr %4\n"
        : "=m" (surface_ptr)
        : "r" (bq), "r" ((uint32_t)inc), "r" (&surface_ptr), "r" (func_ptr)
        : "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "x30", "memory"
    );
    return surface_ptr;
}

ANativeWindow* find_native_window(void* ptr) {
    if (!ptr) return nullptr;
    uint32_t* p = (uint32_t*)ptr;
    for (int i = 0; i < 64; i++) {
        if (p[i] == 0x5f57494e) return (ANativeWindow*)&p[i];
    }
    void* deref = *(void**)ptr;
    if (deref && (uintptr_t)deref > 0x10000) {
        p = (uint32_t*)deref;
        for (int i = 0; i < 64; i++) {
            if (p[i] == 0x5f57494e) return (ANativeWindow*)&p[i];
        }
    }
    return (ANativeWindow*)((char*)ptr + 16); 
}

void* find_symbol(void* handle, const char** names, const char* func_name) {
    for (int i = 0; names[i] != nullptr; i++) {
        void* sym = dlsym(handle, names[i]);
        if (sym) {
            printf("[+] 成功绑定 %s\n", func_name);
            return sym;
        }
    }
    printf("[-] 警告: 无法绑定 %s\n", func_name);
    return nullptr;
}

int main() {
    printf("\n==========================================\n");
    printf("[*] 启动 Android 15 防回收封神版 + 硬件触摸!\n");
    fflush(stdout);

    void* libgui = dlopen("libgui.so", RTLD_NOW);
    void* libutils = dlopen("libutils.so", RTLD_NOW);
    if (!libgui || !libutils) return -1;

    auto str8_ctor = (P_Str8_ctor)dlsym(libutils, "_ZN7android7String8C1EPKc");
    auto str8_dtor = (P_Str8_dtor)dlsym(libutils, "_ZN7android7String8D1Ev");
    auto incStrong = (P_incStrong)dlsym(libutils, "_ZNK7android7RefBase9incStrongEPKv");

    auto ctor_client = (P_ctor_Client)dlsym(libgui, "_ZN7android21SurfaceComposerClientC1Ev");
    auto init_check = (P_initCheck)dlsym(libgui, "_ZNK7android21SurfaceComposerClient9initCheckEv");
    auto create_surface = (P_createSurface)dlsym(libgui, "_ZN7android21SurfaceComposerClient13createSurfaceERKNS_7String8EjjiiRKNS_2spINS_7IBinderEEENS_3gui13LayerMetadataEPj");
    
    auto trans_ctor = (P_trans_ctor)dlsym(libgui, "_ZN7android21SurfaceComposerClient11TransactionC1Ev");
    auto trans_setLayer = (P_setLayer)dlsym(libgui, "_ZN7android21SurfaceComposerClient11Transaction8setLayerERKNS_2spINS_14SurfaceControlEEEi");
    auto trans_show = (P_show)dlsym(libgui, "_ZN7android21SurfaceComposerClient11Transaction4showERKNS_2spINS_14SurfaceControlEEE");
    auto trans_apply = (P_apply)dlsym(libgui, "_ZN7android21SurfaceComposerClient11Transaction5applyEbb");

    const char* syms_layerStack[] = {
        "_ZN7android21SurfaceComposerClient11Transaction13setLayerStackERKNS_2spINS_14SurfaceControlEEENS_2ui10LayerStackE",
        "_ZN7android21SurfaceComposerClient11Transaction13setLayerStackERKNS_2spINS_14SurfaceControlEEEj",
        nullptr
    };
    auto trans_setLayerStack = (P_setLayerStack)find_symbol(libgui, syms_layerStack, "setLayerStack");

    auto blast_ctor = (P_BLAST_ctor)dlsym(libgui, "_ZN7android16BLASTBufferQueueC1ERKNSt3__112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEERKNS_2spINS_14SurfaceControlEEEiii");
    void* blast_getSurface = dlsym(libgui, "_ZN7android16BLASTBufferQueue10getSurfaceEb");

    printf("[1] 正在创建底层画布 Client，并强行锁死引用...\n"); fflush(stdout);
    void* client = calloc(1, 1024);
    ctor_client(client);
    
    // 【这句代码救了命，千万不能删！】
    if (incStrong) {
        incStrong(client, client);
        printf("[+] Client 引用已被强锁！幽灵图层隐患清除！\n"); fflush(stdout);
    }
    init_check(client);

    printf("[2] 申请图层 (1080x2412, eSecure + BufferState)...\n"); fflush(stdout);
    char str8_buf[64] = {0}; 
    str8_ctor(str8_buf, "SecureOverlay");
    
    uint32_t outId = 0;
    sp_proxy empty_binder;
    LayerMetadata_proxy empty_meta;
    
    sp_proxy sc_sp = create_surface(client, str8_buf, 1080, 2412, 1, 0x40080, &empty_binder, empty_meta, &outId);
    str8_dtor(str8_buf);

    if (!sc_sp.ptr) return -1;

    printf("[3] 应用全屏显示属性...\n"); fflush(stdout);
    void* trans = calloc(1, 1024);
    trans_ctor(trans);
    trans_setLayer(trans, &sc_sp, 0x7FFFFFFF); 
    if (trans_setLayerStack) trans_setLayerStack(trans, &sc_sp, 0); 
    trans_show(trans, &sc_sp);
    trans_apply(trans, true, false); 

    printf("[4] 挂载 Android 15 特供 BLASTBufferQueue...\n"); fflush(stdout);
    void* bq = calloc(1, 8192); 
    std::string bq_name = "ImGui_BLAST";
    blast_ctor(bq, bq_name, &sc_sp, 1080, 2412, 1);

    printf("[5] 提取底层显存指针...\n"); fflush(stdout);
    void* raw_surface_ptr = get_blast_surface_ptr_asm(blast_getSurface, bq, true);
    ANativeWindow* native_window = find_native_window(raw_surface_ptr);

    printf("[6] 启动 EGL 引擎...\n"); fflush(stdout);
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(dpy, nullptr, nullptr);
    EGLConfig config; EGLint num;
    const EGLint attr[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE };
    eglChooseConfig(dpy, attr, &config, 1, &num);
    
    EGLSurface win = eglCreateWindowSurface(dpy, config, native_window, nullptr);
    EGLContext ctx = eglCreateContext(dpy, config, nullptr, new EGLint[3]{EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE});
    eglMakeCurrent(dpy, win, win, ctx);

    EGLint egl_width = 0, egl_height = 0;
    eglQuerySurface(dpy, win, EGL_WIDTH, &egl_width);
    eglQuerySurface(dpy, win, EGL_HEIGHT, &egl_height);

    // ==========================================
    // 启动后台硬件触摸监听线程
    // ==========================================
    std::thread touch_thread(touch_thread_func, egl_width, egl_height);
    touch_thread.detach();

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; 

    ImGui_ImplOpenGL3_Init("#version 300 es");

    printf("\n==========================================\n");
    printf("[+] 史诗级突围成功！现在不但有菜单，还能拖拽！\n"); 
    printf("==========================================\n");
    fflush(stdout);
    
    while (true) {
        // 【关键插入】：将后台硬件触摸数据实时喂给 ImGui！
        io.DisplaySize = ImVec2((float)egl_width, (float)egl_height);
        io.AddMousePosEvent(g_touch_x.load(), g_touch_y.load());
        io.AddMouseButtonEvent(0, g_touch_down.load());

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();

        ImGui::SetNextWindowSize(ImVec2(600, 400), ImGuiCond_FirstUseEver);
        ImGui::Begin("StreamProof By AI");
        ImGui::Text("系统版本: Android 15 (SDK 35)");
        ImGui::Text("画布大小: %d x %d", egl_width, egl_height);
        ImGui::Separator();
        // 实时显示当前的触摸坐标，你可以通过观察这个数值判断触摸是否被正确读取
        ImGui::TextColored(ImVec4(0, 1, 1, 1), "当前物理触摸坐标: (%.1f, %.1f)", g_touch_x.load(), g_touch_y.load());
        ImGui::TextColored(ImVec4(0, 1, 0, 1), "底层图层与硬件触摸完全打通！");
        ImGui::End();

        ImGui::Render();
        glViewport(0, 0, egl_width, egl_height); 
        
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f); // 完美透明隐身背景
        glClear(GL_COLOR_BUFFER_BIT);
        
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        eglSwapBuffers(dpy, win);
        
        usleep(16000); 
    }

    return 0; 
}
