// ============================================================================
// polygon_benchmark.cpp
// Estudo experimental: FPS x quantidade de polígonos x iluminação x texturas
// OpenGL + GLUT/FreeGLUT, C++ único arquivo.
//
// Compilação Linux:
//   g++ -O2 -o bench polygon_benchmark.cpp -lGL -lGLU -lglut -lm
// Compilação Windows (MinGW + FreeGLUT):
//   g++ -O2 -o bench.exe polygon_benchmark.cpp -lopengl32 -lglu32 -lfreeglut -lwinmm
// Compilação Windows (MSVC + FreeGLUT):
//   cl /O2 polygon_benchmark.cpp opengl32.lib glu32.lib freeglut.lib
//
// Uso interativo: execute o programa. No console sai o log FPS, hardware e resultados.
// CSV é escrito em results.csv no diretório atual.
//
// Uso em modo automático (batch):
//   bench --auto --level N --light L --tex T --duration MS --warmup MS
//   - inicia já com a configuração pedida;
//   - mede por 'duration' ms após 'warmup' ms de aquecimento;
//   - grava uma linha em results.csv e encerra o processo (exit 0).
// ============================================================================

#ifdef _WIN32
  #include <windows.h>
  #include <intrin.h>
  #define FREEGLUT_STATIC
#else
  #include <unistd.h>
  #include <sys/utsname.h>
#endif

#include <GL/glut.h>
#include <GL/glu.h>

/* Correções para headers GL antigos do MinGW */
#ifndef GL_SHADING_LANGUAGE_VERSION
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C
#endif

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <ctime>

// ----- Constantes --------------------------------------------------------
static const float PI = 3.14159265358979323846f;

// ----- Estado da aplicação ----------------------------------------------
static int   g_level      = 0;         // nível de subdivisão / instâncias
static int   g_lightMode  = 0;         // 0 = sem luz, 1 = point, 2 = spot
static bool  g_textures   = false;
static bool  g_paused     = false;
static float g_animTime   = 0.0f;

// ----- Geometria (display lists) ----------------------------------------
static GLuint g_sphereList = 0;
static GLuint g_torusList  = 0;
static GLuint g_groundList = 0;
static GLuint g_texID      = 0;

// ----- Parâmetros do nível atual ----------------------------------------
static int       g_slices    = 0;
static int       g_stacks    = 0;
static int       g_instances = 0;
static long long g_sphereTris = 0;
static long long g_totalTris  = 0;

// ----- FPS --------------------------------------------------------------
static int   g_frameCount = 0;
static int   g_lastTimerMs = 0;
static float g_fps        = 0.0f;

// ----- Medição (10 s por padrão) ----------------------------------------
static bool g_measuring         = false;
static int  g_measureStartMs    = 0;
static int  g_measureFrames     = 0;
static int  g_measureDurationMs = 10000;

// ----- Modo automático (batch) ------------------------------------------
static bool g_autoMode      = false;   // ativado por --auto
static bool g_needAutoStart = false;   // dispara após a janela estar pronta
static int  g_warmupMs      = 1000;    // aquecimento antes de medir

// ----- Caminhos ---------------------------------------------------------
static const char* CSV_FILE  = "results.csv";
static const char* HW_FILE   = "hardware_info.txt";

// =========================================================================
// HARDWARE
// =========================================================================
static std::string getCPUModel() {
#ifdef _WIN32
    char brand[49] = {0};
    int info[4];
    __cpuid(info, 0x80000000);
    if ((unsigned)info[0] >= 0x80000004) {
        __cpuid(info, 0x80000002); memcpy(brand,      info, 16);
        __cpuid(info, 0x80000003); memcpy(brand + 16, info, 16);
        __cpuid(info, 0x80000004); memcpy(brand + 32, info, 16);
    }
    std::string s(brand);
    while (!s.empty() && s.front() == ' ') s.erase(0, 1);
    while (!s.empty() && s.back()  == ' ') s.pop_back();
    return s.empty() ? std::string("unknown") : s;
#else
    FILE* f = fopen("/proc/cpuinfo", "r");
    if (!f) return "unknown";
    char line[1024];
    std::string result = "unknown";
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "model name", 10) == 0 ||
            strncmp(line, "Hardware",   8) == 0) {
            char* c = strchr(line, ':');
            if (c) {
                char* p = c + 1;
                while (*p == ' ' || *p == '\t') ++p;
                char* nl = strchr(p, '\n');
                if (nl) *nl = '\0';
                result = p;
                break;
            }
        }
    }
    fclose(f);
    return result;
#endif
}

static int getCPUCores() {
#ifdef _WIN32
    SYSTEM_INFO si; GetSystemInfo(&si);
    return (int)si.dwNumberOfProcessors;
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 1;
#endif
}

static unsigned long long getTotalRAMBytes() {
#ifdef _WIN32
    MEMORYSTATUSEX s; s.dwLength = sizeof(s);
    GlobalMemoryStatusEx(&s);
    return s.ullTotalPhys;
#else
    long pages = sysconf(_SC_PHYS_PAGES);
    long psize = sysconf(_SC_PAGE_SIZE);
    return (unsigned long long)pages * (unsigned long long)psize;
#endif
}

static std::string getOSName() {
#ifdef _WIN32
    typedef LONG (WINAPI *RtlGetVersionPtr)(PRTL_OSVERSIONINFOW);
    OSVERSIONINFOEXW osvi; ZeroMemory(&osvi, sizeof(osvi));
    osvi.dwOSVersionInfoSize = sizeof(osvi);
    HMODULE hMod = GetModuleHandleW(L"ntdll.dll");
    if (hMod) {
        RtlGetVersionPtr fn = (RtlGetVersionPtr)GetProcAddress(hMod, "RtlGetVersion");
        if (fn) fn((PRTL_OSVERSIONINFOW)&osvi);
    }
    char buf[128];
    snprintf(buf, sizeof(buf), "Windows %lu.%lu build %lu",
             osvi.dwMajorVersion, osvi.dwMinorVersion, osvi.dwBuildNumber);
    return buf;
#else
    struct utsname u;
    if (uname(&u) == 0) {
        return std::string(u.sysname) + " " + u.release + " (" + u.machine + ")";
    }
    return "unknown";
#endif
}

static void printGLInfo(FILE* out) {
    const GLubyte* vendor   = glGetString(GL_VENDOR);
    const GLubyte* renderer = glGetString(GL_RENDERER);
    const GLubyte* version  = glGetString(GL_VERSION);
    const GLubyte* glsl     = glGetString(GL_SHADING_LANGUAGE_VERSION);
    fprintf(out, "OpenGL Vendor     : %s\n", vendor   ? (const char*)vendor   : "?");
    fprintf(out, "OpenGL Renderer   : %s\n", renderer ? (const char*)renderer : "?");
    fprintf(out, "OpenGL Version    : %s\n", version  ? (const char*)version  : "?");
    fprintf(out, "GLSL Version      : %s\n", glsl     ? (const char*)glsl     : "(none)");

    const char* ext = (const char*)glGetString(GL_EXTENSIONS);
    if (ext && strstr(ext, "GL_NVX_gpu_memory_info")) {
        GLint total = 0;
        glGetIntegerv(0x9048, &total); // GPU_MEMORY_INFO_TOTAL_AVAILABLE_MEMORY_NVX
        fprintf(out, "VRAM (NVX)        : %d MB\n", total / 1024);
    }
    if (ext && strstr(ext, "GL_ATI_meminfo")) {
        GLint vram[4] = {0,0,0,0};
        glGetIntegerv(0x87FB, vram); // TEXTURE_FREE_MEMORY_ATI
        fprintf(out, "VRAM (ATI free)   : %d MB\n", vram[0] / 1024);
    }
}

static void printHardwareInfo() {
    printf("\n================= HARDWARE =================\n");
    printf("CPU              : %s\n", getCPUModel().c_str());
    printf("CPU threads      : %d\n", getCPUCores());
    unsigned long long ram = getTotalRAMBytes();
    printf("RAM total        : %.2f GB\n", ram / (1024.0 * 1024.0 * 1024.0));
    printf("OS               : %s\n", getOSName().c_str());
    printGLInfo(stdout);
    printf("===========================================\n\n");
    fflush(stdout);

    FILE* f = fopen(HW_FILE, "w");
    if (!f) return;
    fprintf(f, "==== Hardware detectado em %s ====\n", __DATE__ " " __TIME__);
    fprintf(f, "CPU              : %s\n", getCPUModel().c_str());
    fprintf(f, "CPU threads      : %d\n", getCPUCores());
    fprintf(f, "RAM total        : %.2f GB\n", ram / (1024.0 * 1024.0 * 1024.0));
    fprintf(f, "OS               : %s\n", getOSName().c_str());
    printGLInfo(f);
    fclose(f);
}

// =========================================================================
// GEOMETRIA
// =========================================================================
static GLuint buildSphereList(int slices, int stacks) {
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    for (int i = 0; i < stacks; ++i) {
        float phi1 = PI * (float)i       / stacks;
        float phi2 = PI * (float)(i + 1) / stacks;
        float sp1 = sinf(phi1), cp1 = cosf(phi1);
        float sp2 = sinf(phi2), cp2 = cosf(phi2);
        glBegin(GL_TRIANGLE_STRIP);
        for (int j = 0; j <= slices; ++j) {
            float th = 2.0f * PI * (float)j / slices;
            float st = sinf(th), ct = cosf(th);
            glNormal3f(sp1 * ct, cp1, sp1 * st);
            glTexCoord2f((float)j / slices, (float)i / stacks);
            glVertex3f(sp1 * ct, cp1, sp1 * st);
            glNormal3f(sp2 * ct, cp2, sp2 * st);
            glTexCoord2f((float)j / slices, (float)(i + 1) / stacks);
            glVertex3f(sp2 * ct, cp2, sp2 * st);
        }
        glEnd();
    }
    glEndList();
    return list;
}

static GLuint buildTorusList(int major, int minor, float R, float r) {
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    for (int i = 0; i < major; ++i) {
        float u1 = 2.0f * PI * (float)i       / major;
        float u2 = 2.0f * PI * (float)(i + 1) / major;
        glBegin(GL_TRIANGLE_STRIP);
        for (int j = 0; j <= minor; ++j) {
            float v = 2.0f * PI * (float)j / minor;
            float cv = cosf(v), sv = sinf(v);
            float x1 = (R + r * cv) * cosf(u1);
            float y1 = (R + r * cv) * sinf(u1);
            float z1 = r * sv;
            glNormal3f(cv * cosf(u1), cv * sinf(u1), sv);
            glVertex3f(x1, y1, z1);
            float x2 = (R + r * cv) * cosf(u2);
            float y2 = (R + r * cv) * sinf(u2);
            float z2 = r * sv;
            glNormal3f(cv * cosf(u2), cv * sinf(u2), sv);
            glVertex3f(x2, y2, z2);
        }
        glEnd();
    }
    glEndList();
    return list;
}

static GLuint buildGroundList(int n) {
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    float half = 10.0f;
    float step = 2.0f * half / n;
    glNormal3f(0, 1, 0);
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            float x1 = -half + i * step, x2 = x1 + step;
            float z1 = -half + j * step, z2 = z1 + step;
            glBegin(GL_QUADS);
            glTexCoord2f((float)i / n,       (float)j / n);       glVertex3f(x1, -1.0f, z1);
            glTexCoord2f((float)(i+1) / n,   (float)j / n);       glVertex3f(x2, -1.0f, z1);
            glTexCoord2f((float)(i+1) / n,   (float)(j+1) / n);   glVertex3f(x2, -1.0f, z2);
            glTexCoord2f((float)i / n,       (float)(j+1) / n);   glVertex3f(x1, -1.0f, z2);
            glEnd();
        }
    }
    glEndList();
    return list;
}

static GLuint createCheckerTexture(int size, int checks) {
    std::vector<unsigned char> data(size * size * 3);
    int block = size / checks;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            int c = (((x / block) + (y / block)) & 1) ? 230 : 30;
            int idx = (y * size + x) * 3;
            data[idx] = data[idx + 1] = data[idx + 2] = (unsigned char)c;
        }
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, size, size, 0,
                 GL_RGB, GL_UNSIGNED_BYTE, data.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    return id;
}

// =========================================================================
// CONFIGURAÇÃO DE NÍVEL / POLYGONS
// =========================================================================
static void rebuildForLevel(int L) {
    int s = 8 << (L < 5 ? L : 5);
    if (s > 256) s = 256;

    int inst = 8 + 8 * L;

    bool needRebuild = (s != g_slices || g_sphereList == 0);
    g_slices    = s;
    g_stacks    = s;
    g_instances = inst;

    if (needRebuild && g_sphereList) {
        glDeleteLists(g_sphereList, 1);
        g_sphereList = 0;
    }
    if (g_sphereList == 0) {
        g_sphereList = buildSphereList(g_slices, g_stacks);
    }

    g_sphereTris = (long long)g_slices * g_stacks * 2;
    long long sphereTotal = g_sphereTris * g_instances;

    long long torusTris  = 128LL * 32LL * 2;
    long long groundTris = 16LL * 16LL * 2;

    g_totalTris = sphereTotal + torusTris + groundTris;

    printf("[LEVEL %d] %dx%d por esfera, %d instâncias -> %lld tris (total %lld)\n",
           L, g_slices, g_stacks, g_instances, sphereTotal, g_totalTris);
    fflush(stdout);
}

// =========================================================================
// ILUMINAÇÃO
// =========================================================================
static void setupLighting() {
    glDisable(GL_LIGHT0);
    glDisable(GL_LIGHT1);
    glDisable(GL_LIGHTING);

    if (g_lightMode == 0) return;

    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);

    GLfloat ambient[]  = { 0.15f, 0.15f, 0.15f, 1.0f };
    GLfloat diffuse[]  = { 0.95f, 0.95f, 0.90f, 1.0f };
    GLfloat specular[] = { 1.00f, 1.00f, 1.00f, 1.0f };

    glLightfv(GL_LIGHT0, GL_AMBIENT,  ambient);
    glLightfv(GL_LIGHT0, GL_DIFFUSE,  diffuse);
    glLightfv(GL_LIGHT0, GL_SPECULAR, specular);

    if (g_lightMode == 1) {
        GLfloat pos[] = { 0.0f, 12.0f, 0.0f, 1.0f };
        glLightfv(GL_LIGHT0, GL_POSITION, pos);
        glLightf (GL_LIGHT0, GL_SPOT_CUTOFF, 180.0f);
    } else {
        GLfloat pos[] = { 6.0f, 12.0f, 6.0f, 1.0f };
        GLfloat dir[] = { -0.5f, -1.0f, -0.5f };
        glLightfv(GL_LIGHT0, GL_POSITION,       pos);
        glLightfv(GL_LIGHT0, GL_SPOT_DIRECTION, dir);
        glLightf (GL_LIGHT0, GL_SPOT_CUTOFF,    30.0f);
        glLightf (GL_LIGHT0, GL_SPOT_EXPONENT,   8.0f);
    }

    GLfloat matAmbient[]  = { 0.2f, 0.2f, 0.2f, 1.0f };
    GLfloat matDiffuse[]  = { 0.8f, 0.8f, 0.8f, 1.0f };
    GLfloat matSpecular[] = { 0.6f, 0.6f, 0.6f, 1.0f };
    GLfloat shininess     = 32.0f;
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT,   matAmbient);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE,   matDiffuse);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR,  matSpecular);
    glMaterialf (GL_FRONT_AND_BACK, GL_SHININESS, shininess);
}

// =========================================================================
// CSV
// =========================================================================
static void ensureCSVHeader() {
    FILE* f = fopen(CSV_FILE, "r");
    if (f) { fclose(f); return; }
    f = fopen(CSV_FILE, "w");
    if (!f) return;
    fprintf(f, "level,triangles,light_mode,textures,avg_fps,duration_ms,frames\n");
    fclose(f);
}

static void appendCSV(int level, long long tris, int lightMode,
                      bool tex, float avgFps, int durMs, int frames) {
    FILE* f = fopen(CSV_FILE, "a");
    if (!f) return;
    fprintf(f, "%d,%lld,%d,%d,%.4f,%d,%d\n",
            level, tris, lightMode, tex ? 1 : 0, avgFps, durMs, frames);
    fclose(f);
}

// =========================================================================
// MEDIÇÃO
// =========================================================================
static void stopMeasure() {
    if (!g_measuring) return;
    g_measuring = false;
    int elapsed = glutGet(GLUT_ELAPSED_TIME) - g_measureStartMs;
    float avg = (elapsed > 0)
              ? (g_measureFrames * 1000.0f / elapsed)
              : 0.0f;
    printf("[MEASURE] level=%d tris=%lld light=%d tex=%d dur=%dms frames=%d FPS=%.2f\n",
           g_level, g_totalTris, g_lightMode, (int)g_textures,
           elapsed, g_measureFrames, avg);
    fflush(stdout);
    appendCSV(g_level, g_totalTris, g_lightMode, g_textures, avg,
              elapsed, g_measureFrames);

    if (g_autoMode) exit(0);   // modo batch: termina após gravar o CSV
}

static void measureTimer(int) {
    if (!g_measuring) return;
    int elapsed = glutGet(GLUT_ELAPSED_TIME) - g_measureStartMs;
    if (elapsed >= g_measureDurationMs) { stopMeasure(); return; }
    glutTimerFunc(100, measureTimer, 0);
}

static void startMeasure() {
    if (g_measuring) return;
    g_measuring      = true;
    g_measureFrames  = 0;
    g_measureStartMs = glutGet(GLUT_ELAPSED_TIME);
    printf("[MEASURE] iniciando (%d ms) level=%d tris=%lld light=%d tex=%d\n",
           g_measureDurationMs, g_level, g_totalTris, g_lightMode, (int)g_textures);
    fflush(stdout);
    glutTimerFunc(100, measureTimer, 0);
}

static void startMeasureDeferred(int) { startMeasure(); }

// =========================================================================
// DESENHO
// =========================================================================
static void drawText(float x, float y, const char* s) {
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
    int w = glutGet(GLUT_WINDOW_WIDTH);
    int h = glutGet(GLUT_WINDOW_HEIGHT);
    gluOrtho2D(0, w, 0, h);
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();

    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glColor3f(1, 1, 1);
    glRasterPos2f(x, y);
    while (*s) glutBitmapCharacter(GLUT_BITMAP_9_BY_15, *s++);

    glPopMatrix(); glMatrixMode(GL_PROJECTION);
    glPopMatrix(); glMatrixMode(GL_MODELVIEW);
}

static void display() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glLoadIdentity();
    gluLookAt(0.0, 7.0, 20.0,
              0.0, 0.0, 0.0,
              0.0, 1.0, 0.0);

    if (!g_paused) g_animTime += 0.016f;

    setupLighting();

    if (g_textures) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, g_texID);
    } else {
        glDisable(GL_TEXTURE_2D);
    }

    glColor3f(0.55f, 0.55f, 0.55f);
    glCallList(g_groundList);

    glPushMatrix();
    glRotatef(g_animTime * 20.0f, 0.0f, 1.0f, 0.0f);
    glRotatef(90.0f, 1.0f, 0.0f, 0.0f);
    glColor3f(0.85f, 0.45f, 0.20f);
    glCallList(g_torusList);
    glPopMatrix();

    for (int i = 0; i < g_instances; ++i) {
        float a = 2.0f * PI * (float)i / (float)g_instances + g_animTime * 0.4f;
        float r = 4.5f + (i % 3) * 0.6f;
        float x = r * cosf(a);
        float z = r * sinf(a);
        float y = sinf(g_animTime * 1.8f + i * 0.8f) * 0.6f;
        glPushMatrix();
        glTranslatef(x, y, z);
        glColor3f(0.30f + 0.70f * ((i * 3) % 5) / 4.0f,
                  0.30f + 0.70f * ((i * 5) % 5) / 4.0f,
                  0.30f + 0.70f * ((i * 7) % 5) / 4.0f);
        glCallList(g_sphereList);
        glPopMatrix();
    }

    char buf[256];
    const char* lightNames[3] = { "none", "point", "spot" };
    snprintf(buf, sizeof(buf),
             "FPS: %.1f | Level: %d | Tris: %lld | Light: %s | Tex: %s%s",
             g_fps, g_level, g_totalTris, lightNames[g_lightMode],
             g_textures ? "ON" : "OFF",
             g_measuring ? " | [MEDINDO]" : "");
    drawText(10, glutGet(GLUT_WINDOW_HEIGHT) - 20, buf);

    ++g_frameCount;
    if (g_measuring) ++g_measureFrames;

    glutSwapBuffers();
}

static void idle() {
    if (g_needAutoStart) {
        g_needAutoStart = false;
        glutTimerFunc(g_warmupMs, startMeasureDeferred, 0);
    }
    glutPostRedisplay();
}

static void timer1s(int) {
    int now = glutGet(GLUT_ELAPSED_TIME);
    int dt  = now - g_lastTimerMs;
    if (dt > 0) {
        g_fps = (g_frameCount * 1000.0f) / dt;
        printf("[FPS] %.2f | level=%d tris=%lld light=%d tex=%d\n",
               g_fps, g_level, g_totalTris, g_lightMode, (int)g_textures);
        fflush(stdout);
    }
    g_frameCount  = 0;
    g_lastTimerMs = now;
    glutTimerFunc(1000, timer1s, 0);
}

static void reshape(int w, int h) {
    if (h == 0) h = 1;
    glViewport(0, 0, w, h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(45.0, (double)w / (double)h, 0.5, 200.0);
    glMatrixMode(GL_MODELVIEW);
}

// =========================================================================
// TECLADO
// =========================================================================
static void keyboard(unsigned char key, int, int) {
    switch (key) {
    case 27: case 'q': case 'Q':
        exit(0);
        break;
    case '+': case '=':
        if (g_level < 20) { ++g_level; rebuildForLevel(g_level); }
        break;
    case '-': case '_':
        if (g_level > 0)  { --g_level; rebuildForLevel(g_level); }
        break;
    case '1': g_lightMode = 0; break;
    case '2': g_lightMode = 1; break;
    case '3': g_lightMode = 2; break;
    case 't': case 'T': g_textures = !g_textures; break;
    case 'p': case 'P': g_paused   = !g_paused;   break;
    case 'm': case 'M': startMeasure();           break;
    case 'h': case 'H': printHardwareInfo();      break;
    case 'r': case 'R':
        g_level = 0; g_lightMode = 0; g_textures = false;
        rebuildForLevel(g_level);
        printf("[RESET] level=0 light=none tex=OFF\n");
        break;
    }
}

// =========================================================================
// MAIN
// =========================================================================
int main(int argc, char** argv) {
    // --- Parse dos argumentos do modo batch (antes do glutInit) ----------
    int  argLevel = 0, argLight = 0, argTex = 0;
    bool argAuto  = false;
    std::vector<char*> glut_argv;
    if (argc > 0) glut_argv.push_back(argv[0]);
    for (int i = 1; i < argc; ++i) {
        std::string s = argv[i];
        if      (s == "--auto")                           argAuto = true;
        else if (s == "--level"    && i + 1 < argc)       argLevel = atoi(argv[++i]);
        else if (s == "--light"    && i + 1 < argc)       argLight = atoi(argv[++i]);
        else if (s == "--tex"      && i + 1 < argc)       argTex   = atoi(argv[++i]);
        else if (s == "--duration" && i + 1 < argc)       g_measureDurationMs = atoi(argv[++i]);
        else if (s == "--warmup"   && i + 1 < argc)       g_warmupMs = atoi(argv[++i]);
        else glut_argv.push_back(argv[i]); // deixa para o GLUT (não deve haver)
    }
    int glut_argc = (int)glut_argv.size();

    glutInit(&glut_argc, glut_argv.data());
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB | GLUT_DEPTH);
    glutInitWindowSize(1024, 768);
    glutCreateWindow("Polygon Benchmark — FPS x Polígonos");

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_NORMALIZE);
    glShadeModel(GL_SMOOTH);
    glClearColor(0.05f, 0.06f, 0.09f, 1.0f);

    ensureCSVHeader();
    printHardwareInfo();

    g_torusList  = buildTorusList(128, 32, 2.5f, 0.9f);
    g_groundList = buildGroundList(16);
    g_texID      = createCheckerTexture(256, 8);

    if (argAuto) {
        g_autoMode      = true;
        g_level         = argLevel;
        g_lightMode     = argLight;
        g_textures      = (argTex != 0);
        rebuildForLevel(g_level);
        g_needAutoStart = true;
    } else {
        rebuildForLevel(g_level);
    }

    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    glutKeyboardFunc(keyboard);
    glutIdleFunc(idle);
    glutTimerFunc(1000, timer1s, 0);

    g_lastTimerMs = glutGet(GLUT_ELAPSED_TIME);

    if (!argAuto) {
        printf("\n================ CONTROLES ================\n");
        printf(" '+' / '-'      : aumenta/diminui nível de polígonos\n");
        printf(" '1'            : sem iluminação (Config A / D)\n");
        printf(" '2'            : point light    (Config B / E)\n");
        printf(" '3'            : spotlight      (Config C / F)\n");
        printf(" 'T'            : alterna texturas ON/OFF\n");
        printf(" 'P'            : pausa/retoma animação\n");
        printf(" 'M'            : inicia medição automática (10 s, grava CSV)\n");
        printf(" 'H'            : reimprime hardware\n");
        printf(" 'R'            : reset (nível 0, sem luz, sem texturas)\n");
        printf(" 'Q' / ESC      : encerra\n");
        printf("===========================================\n\n");
        fflush(stdout);
    }

    glutMainLoop();
    return 0;
}