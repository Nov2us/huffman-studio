/*
 * test_app_lazy.c - P1-3 regression test.
 *
 * 通过 headless App 直接打开一个普通文件，确认：
 *   - 树构建成功；
 *   - 没有提前生成 archive 位流（app->archive == NULL）；
 *   - 显示用的 archive_size 等于 huf_build 算出的 tree.archive_bytes。
 *
 * 这个测试不创建窗口，但会用到 app/app_ui，因此需要链接 GDI+ 和 Win32 库。
 */
#include "../src/app_internal.h"

#include <windows.h>
#include <gdiplus/gdiplus.h>

#include <stdio.h>
#include <wchar.h>

int main(void)
{
    GdiplusStartupInput input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR token = 0;
    App *app;
    int ok;

    if (GdiplusStartup(&token, &input, NULL) != Ok) {
        printf("GDI+ startup failed\n");
        return 1;
    }
    app = app_create(NULL, 96.0f, 1240, 800);
    if (app == NULL) {
        printf("app_create failed\n");
        GdiplusShutdown(token);
        return 1;
    }

    app_open_path(app, L"samples\\random.bin");
    printf("tree_valid=%d archive=%p archive_size=%llu tree_archive=%llu\n",
           app->tree_valid, (void *)app->archive,
           (unsigned long long)app->archive_size,
           (unsigned long long)app->tree.archive_bytes);

    ok = app->tree_valid &&
         app->archive == NULL &&
         app->archive_size == (size_t)app->tree.archive_bytes;

    app_destroy(app);
    GdiplusShutdown(token);
    printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
