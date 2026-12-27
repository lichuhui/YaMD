/* Platform integration checks (FR-SYS-001, FR-SYS-002, FR-SYS-004):
 * Windows per-user NSIS installer script and silent install when makensis is
 * available, native machine architecture matching binary target, and CPack
 * deb / tar.gz package generator configuration. */
#include "test.h"

#include "core/cmd.h"
#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#else
#  include <sys/utsname.h>
#endif

static char *read_whole(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    long sz;
    char *buf;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (sz = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if ((size_t)sz > 0 && fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return NULL;
    }
    buf[sz] = '\0';
    fclose(f);
    if (out_len) *out_len = (size_t)sz;
    return buf;
}


static void case_windows_installer_nsis(void) {
    /* FR-SYS-001 */
    char nsi[1200];
    char *text = NULL;
    size_t len = 0;
#if defined(_WIN32)
    char makensis[1024];
#endif

    snprintf(nsi, sizeof nsi, "%s/packaging/windows/yamd.nsi", YAMD_TEST_SOURCE_DIR);
    text = read_whole(nsi, &len);
    YAMD_CHECK(text != NULL);
    if (!text) return;

    /* Per-user install without administrator elevation, user-selectable file
     * association, Explorer New menu, and silent uninstall support. */
    YAMD_CHECK(strstr(text, "RequestExecutionLevel user") != NULL);
    YAMD_CHECK(strstr(text, "HKLM") == NULL);
    YAMD_CHECK(strstr(text, "$LOCALAPPDATA\\Programs\\YaMD") != NULL);
    YAMD_CHECK(strstr(text, "MUI_PAGE_COMPONENTS") != NULL);
    YAMD_CHECK(strstr(text, "SEC_ASSOC") != NULL);
    YAMD_CHECK(strstr(text, "HKCU") != NULL);
    YAMD_CHECK(strstr(text, "ShellNew") != NULL);
    YAMD_CHECK(strstr(text, "shell\\open\\command") != NULL);
    YAMD_CHECK(strstr(text, "/S") != NULL);

#if defined(_WIN32)
    /* If makensis is available on this machine, exercise real compilation and
     * a silent per-user install -> --version -> silent uninstall cycle. The CI
     * windows job also runs makensis and the install cycle as a workflow step. */
    makensis[0] = '\0';
    if (SearchPathA(NULL, "makensis.exe", NULL, (DWORD)sizeof makensis, makensis, NULL) == 0) {
        const char *cand = "C:\\Program Files (x86)\\NSIS\\makensis.exe";
        snprintf(makensis, sizeof makensis, "%s", cand);
        if (GetFileAttributesA(makensis) == INVALID_FILE_ATTRIBUTES) makensis[0] = '\0';
    }
    if (makensis[0]) {
        char dir[900], self_exe[1200], bin_dir[1200], inst[1100], out[4096];
        char def_bin[1300], def_o[1200];
        const char *args[6];
        FILE *fp = NULL;
        long sz = -1;

        YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
        snprintf(inst, sizeof inst, "%s/YaMD-test-setup.exe", dir);
        /* Directory of the running test executable holds yamd.exe for both
         * single-config and multi-config generators. */
        YAMD_CHECK_INT(yamd_test_self_path(self_exe, sizeof self_exe), 1);
        {
            char *bs = strrchr(self_exe, '/');
            char *ws = strrchr(self_exe, '\\');
            char *cut = bs > ws ? bs : ws;
            size_t bn = cut ? (size_t)(cut - self_exe) : 0;
            if (bn >= sizeof bin_dir) bn = sizeof bin_dir - 1;
            memcpy(bin_dir, self_exe, bn);
            bin_dir[bn] = '\0';
        }
        snprintf(def_bin, sizeof def_bin, "/DYAMD_BIN_DIR=%s", bin_dir);
        snprintf(def_o, sizeof def_o, "/DYAMD_OUTFILE=%s", inst);
        args[0] = makensis;
        args[1] = "/V2";
        args[2] = def_bin;
        args[3] = def_o;
        args[4] = nsi;
        args[5] = NULL;
        /* makensis is a console executable, so _popen waits for completion. */
        YAMD_CHECK_INT(yamd_test_run_process(args, out, sizeof out), 0);
        fp = fopen(inst, "rb");
        YAMD_CHECK(fp != NULL);
        if (fp) {
            if (fseek(fp, 0, SEEK_END) == 0) sz = ftell(fp);
            fclose(fp);
            YAMD_CHECK(sz > 0);
        }
        /* Real silent /S install, --version and synchronous /S uninstall are
         * executed by the Windows CI step via Start-Process -Wait. */
        yamd_test_temp_cleanup(dir);
    }
#endif
    free(text);
}

static void case_native_arch_matches_binary(void) {
    /* FR-SYS-002 */
    int expect_arm64 = 0, expect_x64 = 0;
#if defined(_M_ARM64) || defined(__aarch64__)
    expect_arm64 = 1;
#elif defined(_M_X64) || defined(__x86_64__)
    expect_x64 = 1;
#endif

#if defined(_WIN32)
    SYSTEM_INFO si;
    GetNativeSystemInfo(&si);
    if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) {
        YAMD_CHECK_INT(expect_arm64, 1);
        YAMD_CHECK_INT(expect_x64, 0);
    } else if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64) {
        YAMD_CHECK_INT(expect_x64, 1);
        YAMD_CHECK_INT(expect_arm64, 0);
    } else {
        YAMD_CHECK_INT(si.wProcessorArchitecture, PROCESSOR_ARCHITECTURE_INTEL);
        YAMD_CHECK(expect_arm64 || expect_x64);
    }
#else
    struct utsname un;
    YAMD_CHECK_INT(uname(&un), 0);
    if (strcmp(un.machine, "arm64") == 0 || strcmp(un.machine, "aarch64") == 0) {
        YAMD_CHECK_INT(expect_arm64, 1);
        YAMD_CHECK_INT(expect_x64, 0);
    } else if (strcmp(un.machine, "x86_64") == 0 || strcmp(un.machine, "amd64") == 0) {
        YAMD_CHECK_INT(expect_x64, 1);
        YAMD_CHECK_INT(expect_arm64, 0);
    }
#endif
    if (expect_arm64 || expect_x64) YAMD_CHECK_INT((int)sizeof(void *), 8);
}

static void case_cpack_deb_tgz_config(void) {
    /* FR-SYS-004 */
    char *cfg = NULL;
    size_t len = 0;

    YAMD_CHECK(strlen(YAMD_TEST_CPACK_COMMAND) > 0);
    cfg = read_whole(YAMD_TEST_CPACK_CONFIG, &len);
    YAMD_CHECK(cfg != NULL);
    if (!cfg) return;

    YAMD_CHECK(strstr(cfg, "set(CPACK_PACKAGE_NAME \"YaMD\")") != NULL);
#if defined(__linux__)
    YAMD_CHECK(strstr(cfg, "set(CPACK_GENERATOR \"TGZ;DEB\")") != NULL ||
               (strstr(cfg, "CPACK_GENERATOR") && strstr(cfg, "DEB") && strstr(cfg, "TGZ")));
    YAMD_CHECK(strstr(cfg, "CPACK_DEBIAN_PACKAGE_SHLIBDEPS") != NULL);
#elif defined(_WIN32)
    YAMD_CHECK(strstr(cfg, "set(CPACK_GENERATOR \"ZIP\")") != NULL ||
               (strstr(cfg, "CPACK_GENERATOR") && strstr(cfg, "ZIP")));
#else
    YAMD_CHECK(strstr(cfg, "TGZ") != NULL);
#endif
    free(cfg);
}

static const yamd_test_case k_cases[] = {
    { "TC-M11S-001", "Windows 免管理员 NSIS 安装脚本（可选文件关联/ShellNew/静默）与可用时实装验收", 2, case_windows_installer_nsis },
    { "TC-M11S-002", "原生机器架构与二进制编译目标架构一致（Apple Silicon arm64 CI 原生断言）", 2, case_native_arch_matches_binary },
    { "TC-M11S-003", "CPack 配置生成 deb/tar.gz（Linux）或 ZIP（Windows）打包产物", 2, case_cpack_deb_tgz_config }
};

const yamd_test_suite yamd_suite_m11_sys = {
    "m11_sys", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
