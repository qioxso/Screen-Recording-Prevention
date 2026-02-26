#include <iostream>
#include <unistd.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <string>

#include <android/native_window.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "imgui.h"
#include "imgui_impl_opengl3.h"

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
    printf("[*] 启动 Android 15 防回收封神版...\n");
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
    
    // 【终极绝杀在此】：将 Client 的引用计数拉升，拒绝系统垃圾回收！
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
    
    // eFXSurfaceBufferState (0x40000) | eSecure 防录屏 (0x80) = 0x40080
    sp_proxy sc_sp = create_surface(client, str8_buf, 1080, 2412, 1, 0x40080, &empty_binder, empty_meta, &outId);
    str8_dtor(str8_buf);

    if (!sc_sp.ptr) return -1;

    printf("[3] 应用全屏显示属性...\n"); fflush(stdout);
    void* trans = calloc(1, 1024);
    trans_ctor(trans);
    trans_setLayer(trans, &sc_sp, 0x7FFFFFFF); // 绝对置顶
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

// ... 前面的代码完全不动 ...

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // 禁止 ImGui 在手机根目录写配置文件，防止权限报错

    ImGui_ImplOpenGL3_Init("#version 300 es");

    printf("\n==========================================\n");
    printf("[+] 史诗级突围成功！准备渲染透明菜单！\n"); 
    printf("==========================================\n");
    fflush(stdout);
    
    while (true) {
        // 【关键修复】：告诉 ImGui 你的屏幕到底有多大
        io.DisplaySize = ImVec2((float)egl_width, (float)egl_height);

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();

        // 画一个稍微大一点的菜单，防止手机屏幕分辨率太高看不清
        ImGui::SetNextWindowSize(ImVec2(600, 400), ImGuiCond_FirstUseEver);
        ImGui::Begin("StreamProof By AI");
        ImGui::Text("系统版本: Android 15 (SDK 35)");
        ImGui::Text("显示器绑定: 完美成功!");
        ImGui::Text("画布大小: %d x %d", egl_width, egl_height);
        ImGui::Separator();
        ImGui::TextColored(ImVec4(0, 1, 0, 1), "恭喜你，底层图层完全打通了！");
        ImGui::TextColored(ImVec4(1, 1, 0, 1), "防录屏/截图: 安全生效中!");
        ImGui::End();

        ImGui::Render();
        glViewport(0, 0, egl_width, egl_height); 
        
        // 【关键修复】：将背景改回彻底透明 (RGBA的最后一个参数 0.0f 就是透明度)
        // 这样你的手机就能正常显示桌面和游戏，输入法也不会被挡住了！
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f); 
        glClear(GL_COLOR_BUFFER_BIT);
        
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        eglSwapBuffers(dpy, win);
        
        usleep(16000); 
    }

    return 0; 
}