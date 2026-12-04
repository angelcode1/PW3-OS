"""Adapt the pinned Settings and Wi-Fi screens for the PW3 session."""
def patch_settings(source: str) -> str:
    edits = [
        ('#include "ui.h"\n', '#include "ui.h"\n#include <errno.h>\n#include <signal.h>\n#include <sys/wait.h>\n#include <unistd.h>\n'),
        ('static rect restart_btn, off_btn, kindle_btn;', 'static rect restart_btn, off_btn, kindle_btn, terminal_btn, ssh_btn;\nstatic int ssh_state, ssh_error;\nstatic int ssh_command(const char *arg);'),
        ('int bw = (W - 2 * MARGIN - 40) / 2;', 'int bw = (W - 2 * MARGIN - 80) / 3;'),
        ('off_btn = (rect){MARGIN + bw + 40, 210, bw, 110};',
         'off_btn = (rect){MARGIN + bw + 40, 210, bw, 110};\n'
         '    terminal_btn = (rect){MARGIN + 2 * (bw + 40), 210, bw, 110};'),
        ('kindle_btn = (rect){MARGIN, 350, W - 2 * MARGIN, 110};',
         'int row_w = W - 2 * MARGIN;\n'
         '    int stock_w = row_w * 2 / 3 - 12;\n'
         '    kindle_btn = (rect){MARGIN, 350, stock_w, 110};\n'
         '    ssh_btn = (rect){MARGIN + stock_w + 24, 350, row_w - stock_w - 24, 110};'),
        ('pill(kindle_btn, "Open the stock Kindle UI once", 0);',
         'pill(kindle_btn, "Stock Kindle UI", 0);\n'
         '    ssh_state = ssh_command("status");\n'
         '    const char *label = ssh_error ? "SSH: error" : ssh_state == 1 ? "SSH: on" :\n'
         '        ssh_state == 0 ? "SSH: off" : ssh_state == 4 ? "SSH: saved" : "SSH: unavail.";\n'
         '    pill(ssh_btn, label, 0);'),
        ('pill(off_btn, "Power off", 0);',
         'pill(off_btn, "Power off", 0);\n    pill(terminal_btn, "Terminal", 0);'),
        ('else if (hit(off_btn, e.x, e.y)) press_on(off_btn);',
         'else if (hit(off_btn, e.x, e.y)) press_on(off_btn);\n'
         '            else if (hit(terminal_btn, e.x, e.y)) press_on(terminal_btn);\n'
         '            else if (hit(ssh_btn, e.x, e.y)) press_on(ssh_btn);'),
        ('if (hit(off_btn, e.x, e.y)) return 12;',
         'if (hit(off_btn, e.x, e.y)) return 12;\n'
         '        if (hit(terminal_btn, e.x, e.y)) { launch_terminal(); continue; }\n'
         '        if (hit(ssh_btn, e.x, e.y)) {\n'
         '            int rc = ssh_command(ssh_state == 1 || ssh_state == 4 ? "off" : "on");\n'
         '            ssh_error = rc == 3; draw(); continue;\n'
         '        }'),
    ]
    for before, after in edits:
        if source.count(before) != 1:
            raise ValueError("Upstream Settings layout changed: " + before[:90])
        source = source.replace(before, after, 1)
    marker = 'int main(void) {'
    if source.count(marker) != 1:
        raise ValueError("Upstream Settings main() changed")
    source = source.replace(marker, """/* Terminal lives inside Settings, preserving Home's recovery return codes. */
static int ssh_command(const char *arg) {
    pid_t pid = fork();
    if (!pid) {
        execl("/usr/local/bin/pw3-ssh", "pw3-ssh", arg, (char *)0);
        _exit(2);
    }
    if (pid < 0) return 3;
    int status;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return 3;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 3;
}

static void launch_terminal(void) {
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        execl("/usr/local/bin/term", "term", (char *)0);
        _exit(127);
    }
    if (pid > 0) {
        int status;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    }
    input_drain();
    draw();
}

""" + marker, 1)
    return source.replace('Inkwell on Alpine %s', 'Codex on Alpine %s')


def patch_wifi(source: str) -> str:
    old = "static void update_status(void) {\n    read_status();"
    new = """static void update_status(void) {
    char ssid[sizeof cur_ssid], ip[sizeof cur_ip], state[sizeof cur_state];
    strcpy(ssid, cur_ssid);
    strcpy(ip, cur_ip);
    strcpy(state, cur_state);
    read_status();
    if (!strcmp(ssid, cur_ssid) && !strcmp(ip, cur_ip) && !strcmp(state, cur_state))
        return;"""
    wait = "event e = input_wait(5000);"
    if source.count(old) != 1 or source.count(wait) != 1:
        raise ValueError("Upstream Wi-Fi status loop changed")
    source = source.replace(old, new).replace(wait, "event e = input_wait(wifi_off || boot_offline ? -1 : 5000);")
    edits = [
        ("static int wifi_off;", "static int wifi_off, boot_offline;"),
        ("    wifi_off = access(OFF_FLAG, F_OK) == 0;",
         '    const char *mode = getenv("PW3_NETWORK");\n'
         '    boot_offline = mode && !strcmp(mode, "offline");\n'
         '    wifi_off = access(OFF_FLAG, F_OK) == 0;'),
        ('static void do_scan(void) {\n    if (wifi_off) return;',
         'static void do_scan(void) {\n    if (wifi_off || boot_offline) return;'),
        ('    read_status();\n    read_scan(); /* whatever',
         '    if (!boot_offline && !wifi_off) { read_status(); read_scan(); } /* whatever'),
        ('nnets ? 0 : "Scanning..."', 'boot_offline ? "Offline this boot" : nnets ? 0 : "Scanning..."'),
        ('        if (f) fclose(f);\n        wpa("disconnect", 0, 0, 0);',
         '        if (!f || fclose(f)) { wifi_off = 0; draw_page("Could not save Wi-Fi setting"); return; }\n'
         '        if (!boot_offline) wpa("disconnect", 0, 0, 0);'),
    ]
    for before, after in edits:
        if source.count(before) != 1:
            raise ValueError("Upstream Wi-Fi power control changed: " + before)
        source = source.replace(before, after)
    reconnect = '        unlink(OFF_FLAG);\n        wpa("reconnect", 0, 0, 0);'
    if source.count(reconnect) != 1:
        raise ValueError("Upstream Wi-Fi reconnect action changed")
    return source.replace(reconnect, """        if (unlink(OFF_FLAG) && errno != ENOENT) {
            wifi_off = 1;
            draw_page("Could not save Wi-Fi setting");
            return;
        }
        if (boot_offline) {
            draw_page("Wi-Fi can start next boot with wifi.conf and no OFFLINE file");
            return;
        }
        wpa("reconnect", 0, 0, 0);""")
