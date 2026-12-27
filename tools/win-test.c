/* SPDX-License-Identifier: GPL-3.0-or-later — Copyright (C) 2026 Zachary Blauser */
/* tools/win-test.c — what only a Windows can show: a command runs, in the sh that comes
   with Git and in PowerShell; its deadline and a stop end it, and all it started; escape in
   a menu is escape at once. Until 12-26 no command ever ran there, and nothing said so.
 *
 * tools/tests.c stands on fork, /tmp and sh, so this is a file of its own. It includes
 * hako.c as that one does. `make win-check` builds it here; GitHub runs it on the branch a
 * release comes from (.github/workflows/test-branch.yml), and by hand:
 *   gcc -O1 -Dmain=hako_cli_main -I. tools/win-test.c -o win-test.exe -static -lws2_32 -lpthread
 */
#include "hako.c"
#undef main
#include <tlhelp32.h>

static int fails = 0;
static void ck(int cond, const char *what) {
	printf("%s %s\n", cond ? "  ok  " : "  FAIL", what);
	fflush(stdout);
	if (!cond) fails++;
}
static void ckstr(const char *hay, const char *needle, const char *what) {
	ck(hay && strstr(hay, needle), what);
	if (!hay || !strstr(hay, needle)) printf("         got: %.400s\n", hay ? hay : "(null)");
}

/* A hang is a failure too, and says where */
static const char *doing = "start";
static void *watchdog(void *a) {
	(void)a;
	Sleep(150000);
	printf("  FAIL still busy after 150 s, in: %s\n", doing);
	fflush(stdout);
	ExitProcess(3);
}

static int running(const char *exe) {
	int n = 0;
	PROCESSENTRY32 p;
	p.dwSize = sizeof p;
	HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	for (BOOL ok = Process32First(all, &p); ok; ok = Process32Next(all, &p)) n += !_stricmp(p.szExeFile, exe);
	CloseHandle(all);
	return n;
}

static int wire;                                       /* the editor's end of hako's stdin */
static void *stop_later(void *a) {
	(void)a;
	Sleep(1500);
	if (_write(wire, "{\"type\":\"stop\"}\n", 16) != 16) printf("  FAIL the stop did not go out\n");
	return NULL;
}

/* The same in either shell: `in` names it. many: 5000 lines. four: a program that ends with 4 */
static void commands(const char *in, const char *many, const char *four) {
	char what[200];
	char *r;
	long t0;
#define SAY(...) (snprintf(what, sizeof what, __VA_ARGS__), what)
	doing = in;
	r = hkRunShellCapture("echo one\necho two", 4096, 30);
	ckstr(r, "one", SAY("%s: a command runs and is heard", in));
	ckstr(r, "two", SAY("%s: its second line too", in));
	free(r);
	r = hkRunShellCapture("echo 'h\xC3\xA9llo \xE6\x97\xA5'", 4096, 30);
	ckstr(r, "h\xC3\xA9llo \xE6\x97\xA5", SAY("%s: letters past ASCII come back as they went", in));
	free(r);
	r = hkRunShellCapture("exit 3", 4096, 30);
	ckstr(r, "exit code 3", SAY("%s: its exit code", in));
	free(r);
	r = hkRunShellCapture(four, 4096, 30);
	ckstr(r, "exit code 4", SAY("%s: the exit code of the program it ran last", in));
	free(r);
	r = hkRunShellCapture("no-such-program-here", 4096, 30);
	ckstr(r, "no-such-program-here", SAY("%s: what went wrong is heard as well", in));
	free(r);
	r = hkRunShellCapture(many, 3000, 60);
	ckstr(r, "bytes cut from the middle", SAY("%s: too much to keep loses its middle", in));
	ckstr(r, "\n5000", SAY("%s: and not its end", in));
	free(r);

	int before = running("PING.EXE");
	t0 = hk_time_ms();
	r = hkRunShellCapture("ping -n 60 127.0.0.1", 65536, 3);
	ckstr(r, "timed out after 3s", SAY("%s: a deadline ends it", in));
	ck(hk_time_ms() - t0 < 15000, SAY("%s: when it is due (%ld ms)", in, hk_time_ms() - t0));
	Sleep(300);
	ck(running("PING.EXE") == before, SAY("%s: and what it started", in));
	free(r);

	/* As the editor stops a turn: a line on the pipe hako reads */
	pthread_t t;
	E.pipe_mode = 1;
	E.interrupt = 0;
	pthread_create(&t, NULL, stop_later, NULL);
	t0 = hk_time_ms();
	r = hkRunShellCapture("ping -n 60 127.0.0.1", 65536, 60);
	long took = hk_time_ms() - t0;
	pthread_join(t, NULL);
	ckstr(r, "stopped", SAY("%s: a stop on the wire ends it", in));
	ck(took > 1000 && took < 15000, SAY("%s: when it comes (%ld ms)", in, took));
	ck(E.interrupt, SAY("%s: and the turn with it", in));
	Sleep(300);
	ck(running("PING.EXE") == before, SAY("%s: nothing is left running", in));
	free(r);
	E.pipe_mode = 0;
	E.interrupt = 0;
}

/* A project that carries a curl.exe: hako's own is the one on PATH */
static void planted(void) {
	doing = "planted";
	char dir[MAX_PATH], from[MAX_PATH + 40], line[200] = "";
	GetTempPathA(sizeof dir, dir);
	snprintf(from, sizeof from, "%s\\system32\\hostname.exe", getenv("SystemRoot"));
	ck(SetCurrentDirectoryA(dir) && CopyFileA(from, "curl.exe", FALSE), "a curl.exe in the project's folder");
	char *argv[] = { "curl", "--version", NULL };
	pid_t pid = 0;
	FILE *f = hkRelayCurl(argv, 0, &pid);
	if (f) { if (!fgets(line, sizeof line, f)) line[0] = '\0'; fclose(f); waitpid(pid, NULL, 0); }
	ckstr(line, "curl ", "is not the one hako runs");
	DeleteFileA("curl.exe");
}

/* ctrl+g and :pull: a line of sh given to cmd.exe until 12-26, so neither did a thing.
   This program plays the editor (--as-editor FILE); a folder on this disk plays the site */
static void programs(const char *self) {
	doing = "programs";
	char line[MAX_PATH + 40], dir[MAX_PATH], at[MAX_PATH * 2];
	snprintf(line, sizeof line, "\"%s\" --as-editor", self);
	E.editor = line;
	char *r = clComposeInEditor("h\xC3\xA9llo");
	ckstr(r, "h\xC3\xA9llo\nand more", "ctrl+g: what an editor saves comes back, its line ends as ours");
	free(r);
	GetTempPathA(sizeof dir, dir);
	ck(SetCurrentDirectoryA(dir) && CopyFileA(self, "planted-ed.exe", FALSE), "an editor of that name in the project's folder");
	E.editor = "planted-ed --as-editor";
	r = clComposeInEditor("mine");
	ck(r && !strcmp(r, "mine"), "is not the one that runs");
	free(r);
	E.editor = NULL;
	DeleteFileA("planted-ed.exe");

	snprintf(at, sizeof at, "%shako test/site/tiny/resolve/main", dir);
	hk_fs_mkdirp(hkWinSlash(at));
	hkCatf(at, strlen(at), sizeof at, "/tiny.mlf2");
	FILE *f = fopen(at, "wb");
	for (int i = 0; f && i < 1100; i++) for (int k = 0; k < 1024; k++) fputc(i, f);
	if (f) fclose(f);
	snprintf(at, sizeof at, "HAKO_HF_BASE=file:///%shako%%20test/site", hkWinSlash(dir));
	_putenv(at);
	snprintf(at, sizeof at, "HOME=%shako test/home", dir);
	_putenv(at);
	ck(hkPullModel("tiny") == 0, ":pull fetches a model, into a home with a space in its name");
	char *got = hkMithraeumFirstAvailable();
	ckstr(got, "tiny", "and it is there");
	free(got);
}

/* Keys as a console hands them over: down, then up */
static void press(HANDLE in, const char *keys) {
	for (; *keys; keys++) {
		INPUT_RECORD ir[2];
		memset(ir, 0, sizeof ir);
		for (int i = 0; i < 2; i++) {
			ir[i].EventType = KEY_EVENT;
			ir[i].Event.KeyEvent.bKeyDown = !i;
			ir[i].Event.KeyEvent.wRepeatCount = 1;
			ir[i].Event.KeyEvent.uChar.UnicodeChar = (WCHAR)*keys;
		}
		DWORD n = 0;
		WriteConsoleInputW(in, ir, 2, &n);
	}
}

static void keys(void) {
	doing = "keys";
	HANDLE was = GetStdHandle(STD_INPUT_HANDLE), in = INVALID_HANDLE_VALUE;
	for (int own = 0; own < 2 && in == INVALID_HANDLE_VALUE; own++) {
		if (own && !AllocConsole()) break;           /* a runner may start us without one */
		in = CreateFileA("CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	}
	if (in == INVALID_HANDLE_VALUE) { printf("  skip  keys: this machine gives no console\n"); return; }
	SetStdHandle(STD_INPUT_HANDLE, in);
	FlushConsoleInputBuffer(in);
	SetConsoleMode(in, ENABLE_VIRTUAL_TERMINAL_INPUT | ENABLE_PROCESSED_INPUT);
	cl_raw_active = 1;
	char a = 0, b = 0;
	press(in, "\x1b");
	ck(clReadByteTimeout(&a, 1000) && a == 0x1b, "keys: escape arrives");
	long t0 = hk_time_ms();
	int more = clReadByteTimeout(&b, 50);
	long took = hk_time_ms() - t0;
	ck(!more && took < 2000, "keys: nothing follows it, and the wait for more ends");
	press(in, "\x1b[A");
	char up[4] = "";
	for (int i = 0; i < 3; i++) if (!clReadByteTimeout(up + i, 1000)) break;
	ck(!strcmp(up, "\x1b[A"), "keys: an arrow is read whole");
	cl_raw_active = 0;
	SetStdHandle(STD_INPUT_HANDLE, was);
	CloseHandle(in);
}

int main(int argc, char **argv) {
	if (argc > 2 && !strcmp(argv[1], "--as-editor")) {
		FILE *f = fopen(argv[2], "a");              /* text: its line ends are CR LF */
		return !f || fputs("\nand more\n", f) < 0 || fclose(f);
	}
	pthread_t w;
	pthread_create(&w, NULL, watchdog, NULL);
	int p[2];
	if (_pipe(p, 4096, _O_BINARY) || _dup2(p[0], 0)) { printf("  FAIL no pipe\n"); return 2; }
	_close(p[0]);
	wire = p[1];
	SetHandleInformation((HANDLE)_get_osfhandle(wire), HANDLE_FLAG_INHERIT, 0);
	setvbuf(stdin, NULL, _IONBF, 0);

	char sh[MAX_PATH] = "";
	if (hkWinSh(sh, sizeof sh)) {
		printf("sh: %s\n", sh);
		commands("sh", "seq 1 5000", "sh -c 'exit 4'");
	} else printf("  skip  sh: no Git here\n");

	/* A stock Windows has none */
	char stock[MAX_PATH * 4], root[MAX_PATH];
	GetWindowsDirectoryA(root, sizeof root);
	snprintf(stock, sizeof stock, "PATH=%s\\system32;%s;%s\\System32\\WindowsPowerShell\\v1.0", root, root, root);
	_putenv(stock);
	ck(!hkWinSh(sh, sizeof sh), "stock Windows: no sh to find");
	commands("PowerShell", "1..5000", "cmd /c exit 4");
	planted();
	GetModuleFileNameA(NULL, sh, sizeof sh);
	programs(sh);
	keys();
	printf(fails ? "win-test: %d FAILED\n" : "win-test: commands, programs, a stop and keys work here\n", fails);
	return fails != 0;
}
