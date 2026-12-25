/* YaMD version, in one place: the executable prints it (docs/06 §6.5.1 loop 1)
 * and the crash report and log name it. */
#ifndef YAMD_VERSION_H
#define YAMD_VERSION_H

#define YAMD_VERSION_MAJOR 0
#define YAMD_VERSION_MINOR 3
#define YAMD_VERSION_PATCH 10
#define YAMD_VERSION_STRING "0.3.10"

/* The CUI release YaMD is pinned to (docs/05 NFR-STAB-014). Keep in step with
 * third_party/cui/CMakeLists.txt. */
#define YAMD_CUI_VERSION_STRING "1.5.0"

/* The public source repository, shown as a link in Help > About YaMD. */
#define YAMD_REPO_URL "https://github.com/lichuhui/YaMD"

/* The line printed by `yamd --version`. */
const char *yamd_version_line(void);

#endif /* YAMD_VERSION_H */
