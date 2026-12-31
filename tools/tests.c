/* SPDX-License-Identifier: GPL-3.0-or-later — Copyright (C) 2026 Zachary Blauser */
/* tools/tests.c — unit tests for the pieces of hako with real platform surface:
   the grep/glob matcher, the directory walker, URL validation, the HTML
   stripper, the diff preview and the shell timeout.
 *
 * Build and run with `make test`. It includes hako.c with the entry
 * point renamed, so the helpers are called directly with no model, no network
 * and no trust file.
 *
 * The point of it is portability as much as correctness: this is the piece of
 * v0.2.4 with the most platform surface (readdir, musl vs glibc, 32-bit size_t)
 * and it is meant to be run on every target — including iSh, where the agent
 * has to survive an emulated 32-bit i386 userland.
 */
#define HAKO_UNIT 1     /* helpers only another build calls (hkHakmReply: wasm) */
#include "hako.c"
#undef main
#ifndef _WIN32
#include <sys/resource.h>
#include <sys/mman.h>
#endif

static int fails = 0;
static void ck(int cond, const char *what) {
	if (!cond) { printf("FAIL %s\n", what); fails++; }
}
static void ckstr(const char *hay, const char *needle, const char *what) {
	if (!hay || !strstr(hay, needle)) { printf("FAIL %s (got: %.200s)\n", what, hay ? hay : "(null)"); fails++; }
}
static void cknot(const char *hay, const char *needle, const char *what) {
	if (hay && strstr(hay, needle)) { printf("FAIL %s\n", what); fails++; }
}


/* --- the same tools through hkExecTool: aliases, gates, wire schema --- */
static void dispatch_tests(void) {
	char cmd[512];
	char *r;

	char tmpl2[]="/tmp/hakodispXXXXXX"; char *root=mkdtemp(tmpl2);
	 snprintf(cmd,sizeof(cmd),"printf 'int zeta(void);\\n' > %s/z.c",root);
	if(system(cmd)){} if(chdir(root)){}

	/* Non-tty with no auto-approve: the approval gate denies before the tool
	   is ever reached. This is the existing order, shared with read_file. */
	r=hkExecTool("grep","{\"pattern\":\"zeta\"}");
	ckstr(r,"denied","grep denied when it cannot ask"); free(r);

	/* Past the gate, project trust must still bite before anything walks disk. */
	E.ai_auto_approve=1;
	r=hkExecTool("grep","{\"pattern\":\"zeta\"}");
	ckstr(r,"not trusted","grep refused without project trust"); free(r);
	r=hkExecTool("glob","{\"pattern\":\"*.c\"}");
	ckstr(r,"not trusted","glob refused without project trust"); free(r);

	hkGrantProjectTrust();
	hkRepeatReset();   /* the repeat guard counts a window, and the two refusal
	                      probes above used the same signature as the calls below */

	r=hkExecTool("grep","{\"pattern\":\"zeta\"}");      ckstr(r,"z.c:1:","grep via hkExecTool"); free(r);
	r=hkExecTool("search","{\"pattern\":\"zeta\"}");    ckstr(r,"z.c:1:","alias search->grep"); free(r);
	r=hkExecTool("rg","{\"query\":\"zeta\"}");          ckstr(r,"z.c:1:","alias rg + param query"); free(r);
	r=hkExecTool("glob","{\"pattern\":\"*.c\"}");       ckstr(r,"z.c","glob via hkExecTool"); free(r);
	r=hkExecTool("find_files","{\"pattern\":\"*.c\"}"); ckstr(r,"z.c","alias find_files->glob"); free(r);
	r=hkExecTool("web_fetch","{\"url\":\"ftp://x/y\"}");ckstr(r,"http://","web_fetch rejects scheme"); free(r);
	r=hkExecTool("fetch","{\"url\":\"ftp://x/y\"}");    ckstr(r,"http://","alias fetch->web_fetch"); free(r);

	/* The guard has to survive ALTERNATION: a model bouncing between two
	   useless calls used to reset the counter on every switch and loop until
	   the tool cap. */
	hkRepeatReset();
	for (int i = 0; i < 3; i++) {
		r = hkExecTool("read_file", "{\"path\":\"z.c\"}");  free(r);
		r = hkExecTool("list_dir", "{\"path\":\".\"}");      free(r);
	}
	r = hkExecTool("read_file", "{\"path\":\"z.c\"}");
	ckstr(r, "already run", "repeat guard catches alternating calls"); free(r);
	hkRepeatReset();
	r = hkExecTool("read_file", "{\"path\":\".\"}");
	ckstr(r, "is a directory", "read_file on a directory is an error, not 0 bytes"); free(r);

	/* both wire formats must carry the three new tools */
	for(int fmt=0;fmt<2;fmt++){
		char *sc=hkBuildToolsSchema(fmt);
		ckstr(sc,"\"grep\"","schema has grep"); ckstr(sc,"\"glob\"","schema has glob");
		ckstr(sc,"\"web_fetch\"","schema has web_fetch");
		cknot(sc,"\"\"","schema has no empty name");
		free(sc);
	}
	if(chdir("/tmp")==0){ snprintf(cmd,sizeof(cmd),"rm -rf %s",root); if(system(cmd)){} }
	}

/* --- diff preview --- */
static void diff_tests(void) {
	char tmpl[] = "/tmp/hakodiffXXXXXX";
	char *root = mkdtemp(tmpl);
	char cmd[512];
	if (!root) { printf("FAIL diff mkdtemp\n"); fails++; return; }
	snprintf(cmd, sizeof(cmd),
		"printf 'one\\ntwo\\nthree\\nfour\\n' > %s/f.txt", root);
	if (system(cmd)) {}
	if (chdir(root)) {}

	/* whole-file write: unchanged head and tail must be folded away */
	char *d = hkDiffPreview("write_file",
		"{\"path\":\"f.txt\",\"content\":\"one\\ntwo CHANGED\\nthree\\nfour\\n\"}", 0);
	ckstr(d, "- two",          "diff shows removed line");
	ckstr(d, "+ two CHANGED",  "diff shows added line");
	ckstr(d, "unchanged line above", "diff folds the common head");
	ckstr(d, "unchanged line", "diff folds the common tail");
	cknot(d, "- three",        "diff does not show unchanged lines");
	free(d);

	/* a brand new file is all additions, not a crash */
	d = hkDiffPreview("write_file", "{\"path\":\"new.txt\",\"content\":\"a\\nb\\n\"}", 0);
	ckstr(d, "+ a", "diff of a new file lists its lines");
	cknot(d, "- ",  "diff of a new file removes nothing");
	free(d);

	/* identical content must say so rather than print the file */
	d = hkDiffPreview("write_file",
		"{\"path\":\"f.txt\",\"content\":\"one\\ntwo\\nthree\\nfour\\n\"}", 0);
	ckstr(d, "identical", "diff reports an identical rewrite");
	free(d);

	d = hkDiffPreview("edit_file",
		"{\"path\":\"f.txt\",\"old\":\"two\",\"new\":\"2\"}", 0);
	ckstr(d, "- two", "edit_file diff shows the old snippet");
	ckstr(d, "+ 2",   "edit_file diff shows the new snippet");
	free(d);

	d = hkDiffPreview("edit_lines",
		"{\"path\":\"f.txt\",\"start\":2,\"end\":3,\"new\":\"II\\nIII\\n\"}", 0);
	ckstr(d, "- two",   "edit_lines diff shows the replaced range");
	ckstr(d, "+ II",    "edit_lines diff shows the replacement");
	free(d);

	/* reads are not writes: nothing to preview */
	d = hkDiffPreview("read_file", "{\"path\":\"f.txt\"}", 0);
	ck(d == NULL, "no diff for a read");
	free(d);

	if (chdir("/tmp") == 0) { snprintf(cmd, sizeof(cmd), "rm -rf %s", root); if (system(cmd)) {} }
}

/* WCAG's contrast of two colors, 1 to 21, worked out apart from hako's own */
static double th_contrast(unsigned a, unsigned b) {
	double l[2];
	for (int j = 0; j < 2; j++) {
		unsigned c = j ? b : a;
		double v[3];
		for (int i = 0; i < 3; i++) { double x = (c >> (16 - 8 * i) & 255) / 255.0; v[i] = x * (x * (x * 0.305306011 + 0.682171111) + 0.012522878); }
		l[j] = 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2] + 0.05;
	}
	return l[0] > l[1] ? l[0] / l[1] : l[1] / l[0];
}
static void *shell_ctrl_c(void *a) { (void)a; usleep(400000); E.interrupt = 1; return NULL; }

/* --- shell timeout: the cap has to be real on every platform, not only where
   coreutils `timeout` happens to exist --- */
#ifndef _WIN32
static void *shell_as_a_turn(void *a) {
	(void)a;
	hkBlockWinch();
	return hkRunShellCapture("sh -c 'trap \"echo got it; exit 0\" USR1; kill -USR1 $$; sleep 2; echo never came'; (yes; echo \"ended $?\" >&2) | head -1", 4096, 10);
}
#endif
static void shell_tests(void) {
	long t0 = hk_time_ms();
	char *r = hkRunShellCapture("echo alive", 4096, 5);
	long dt = hk_time_ms() - t0;
	ckstr(r, "alive", "shell runs a normal command");
	ck(dt < 4000, "a fast command does not wait for the timeout");
	free(r);

	t0 = hk_time_ms();
	r = hkRunShellCapture("sleep 30", 4096, 2);
	dt = hk_time_ms() - t0;
	ckstr(r, "timed out", "a hung command is killed and reported");
	ck(dt < 12000, "the kill happens near the deadline");
	printf("  (sleep 30 with a 2s limit returned in %ldms)\n", dt);
	free(r);

	/* a child's background job dies with it: the kill reaches the whole group */
	t0 = hk_time_ms();
	r = hkRunShellCapture("sleep 30 & sleep 30; echo never", 4096, 2);
	dt = hk_time_ms() - t0;
	ck(dt < 12000 && (!r || !strstr(r, "never")), "a timeout kills the command's children too");
	free(r);

	/* a command never gets the keyboard: reading stdin is end-of-input, at once */
	t0 = hk_time_ms();
	r = hkRunShellCapture("read x; echo got:$x.", 4096, 5);
	dt = hk_time_ms() - t0;
	ckstr(r, "got:.", "a command reading stdin gets end-of-input, not the keyboard");
	ck(dt < 3000, "and does not wait for it");
	free(r);

	/* exit status survives the capture */
	r = hkRunShellCapture("exit 3", 4096, 5);
	ckstr(r, "exit code 3", "a silent failing command reports its exit code");
	free(r);

	/* ctrl-c stops a running command (and a subagent, which runs this way): it waited out the deadline */
	t0 = hk_time_ms();
	{
		pthread_t th;
		pthread_create(&th, NULL, shell_ctrl_c, NULL);
		r = hkRunShellCapture("sleep 30", 4096, 20);
		pthread_join(th, NULL);
	}
	dt = hk_time_ms() - t0;
	E.interrupt = 0;
	ckstr(r, "stopped: the user pressed ctrl-c", "ctrl-c stops a running command, and says so");
	ck(dt < 5000, "at once, not at its deadline");
	free(r);

	/* a command has its signals as a shell would give them, whichever thread starts it */
	{
		pthread_t th;
		void *got = NULL;
		void (*was)(int) = signal(SIGPIPE, SIG_IGN);      /* as hako runs */
		pthread_create(&th, NULL, shell_as_a_turn, NULL);
		pthread_join(th, &got);
		signal(SIGPIPE, was);
		ckstr(got, "got it", "a command hears a signal sent to it: a turn's thread holds some back");
		cknot(got, "never came", "and at once");
		ckstr(got, "ended 141", "a program whose reader is gone ends without a word, as in a shell");
		free(got);
	}

	/* the ceiling holds even when the model asks for more */
	r = hkRunShellCapture("echo capped", 4096, 99999);
	ckstr(r, "capped", "an over-large timeout is clamped, not rejected");
	free(r);
}

/* --- the --pipe approval handshake, which is what hake's Rei pane and the
   browser both speak. The names on both sides have to match exactly; they did
   not, and a write tool blocked the pane forever. --- */
/* Point stdin/stdout at files for a pipe-mode call, at the fd level: musl
   declares stdin/stdout const, so the old `stdout = fopen(...)` did not build. */
static int io_so = -1, io_si = -1;
static void io_redirect(const char *in, const char *out) {
	fflush(stdout);
	io_so = dup(1); io_si = dup(0);
	int o = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0644), i = open(in, O_RDONLY);
	if (o >= 0) { dup2(o, 1); close(o); }
	if (i >= 0) { dup2(i, 0); close(i); }
	clearerr(stdin);
}
static void io_restore(void) {
	fflush(stdout);
	if (io_so >= 0) { dup2(io_so, 1); close(io_so); io_so = -1; }
	if (io_si >= 0) { dup2(io_si, 0); close(io_si); io_si = -1; }
	clearerr(stdin);
}

static void pipe_tests(void) {
	char tmpl[] = "/tmp/hakopipeXXXXXX";
	char *root = mkdtemp(tmpl);
	char cmd[512], outp[256], inp[256];
	if (!root) { printf("FAIL pipe mkdtemp\n"); fails++; return; }
	snprintf(cmd, sizeof(cmd), "printf 'alpha\\nbeta\\n' > %s/f.txt", root);
	if (system(cmd)) {}
	if (chdir(root)) {}
	hkGrantProjectTrust();

	snprintf(inp,  sizeof(inp),  "%s/in.jsonl",  root);
	snprintf(outp, sizeof(outp), "%s/out.jsonl", root);
	FILE *w = fopen(inp, "w");
	fputs("{\"type\":\"approve\",\"id\":1,\"answer\":\"y\"}\n", w);
	fclose(w);

	E.ai_auto_approve = 0;
	E.pipe_mode = 1;
	io_redirect(inp, outp);
	char *res = hkExecTool("write_file",
		"{\"path\":\"f.txt\",\"content\":\"alpha\\nBETA\\n\"}");
	io_restore();
	E.pipe_mode = 0;

	char *emitted = hkReadFileAll(outp, 100000);
	ckstr(emitted, "\"type\":\"tool_request\"", "pipe emits tool_request");
	ckstr(emitted, "\"name\":\"write_file\"",   "tool_request carries name");
	ckstr(emitted, "\"kind\":\"write\"",        "tool_request carries kind");
	ckstr(emitted, "\"diff\":\"",                "tool_request carries a diff");
	ckstr(emitted, "- beta",                      "pipe diff shows the removed line");
	ckstr(emitted, "+ BETA",                      "pipe diff shows the added line");
	/* the whole event must stay on one line or the reader splits it in half */
	ck(strchr(emitted, '\n') == emitted + strlen(emitted) - 1,
	   "tool_request is a single JSONL line");
	ckstr(res, "wrote",                            "an approved write goes through");
	ckstr(res, "wrote 11 bytes to f.txt (",        "the result names the file from the project, not the whole path");
	ck(res && !strstr(res, root),                  "the project's absolute path stays out of the result");
	free(emitted); free(res);

	/* and a denial must come back as a denial, not a hang */
	w = fopen(inp, "w");
	fputs("{\"type\":\"approve\",\"id\":2,\"answer\":\"n\"}\n", w);
	fclose(w);
	E.pipe_mode = 1;
	io_redirect(inp, outp);
	res = hkExecTool("write_file", "{\"path\":\"f.txt\",\"content\":\"nope\\n\"}");
	io_restore();
	E.pipe_mode = 0;
	ckstr(res, "denied", "a denied write is refused");
	free(res);

	/* :login in the Rei pane: the pasted key comes over the wire. It asks with an
	   input_request and takes the answer; a raw fgets took the pane's next JSON
	   line as the key, and printed its prompt onto the wire */
	char key[256];
	const char *answers[][2] = {
		{"{\"type\":\"answer\",\"answer\":\"sk-FAKE-pipe\"}\n", "the answer is the key, not its JSON line"},
		{"{\"type\":\"prompt\",\"text\":\"sk-FAKE-older\"}\n", "a pane without input_request sends it as a prompt, and that works too"},
	};
	for (int a = 0; a < 2; a++) {
		w = fopen(inp, "w");
		fputs(answers[a][0], w);
		fclose(w);
		E.pipe_mode = 1;
		io_redirect(inp, outp);
		clReadHidden("API key", key, sizeof key);
		io_restore();
		E.pipe_mode = 0;
		emitted = hkReadFileAll(outp, 100000);
		ckstr(emitted, "{\"type\":\"input_request\",\"prompt\":\"paste API key", "a hidden read over the pipe asks with input_request");
		ckstr(emitted, "\"hidden\":1", "the ask says the answer is hidden");
		ck(emitted && emitted[0] == '{' && strchr(emitted, '\n') == emitted + strlen(emitted) - 1,
		   "the ask is one JSON line, nothing raw on the wire");
		ck(!strcmp(key, a ? "sk-FAKE-older" : "sk-FAKE-pipe"), answers[a][1]);
		free(emitted);
	}

	/* a small model's broken tool calls must not go back to the provider as sent:
	   solar-mini named a call with a whole shell command, and sent arguments that
	   were not JSON; each went back on every request after it, nous refused every
	   one ("Invalid function arguments") and the chat was stuck */
	aiData fd;
	memset(&fd, 0, sizeof fd);
	clInitAI(&fd);
	int was_auto = E.ai_auto_approve;
	E.ai_auto_approve = 1;
	int ran = hkFnToolExecAll(&fd,
		"{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":null,\"tool_calls\":["
		"{\"id\":\"c1\",\"type\":\"function\",\"function\":{\"name\":\"sh test_tally.sh 2>&1 | tail -30\",\"arguments\":\"{}\"}},"
		"{\"id\":\"c2\",\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"path\\\": \\\"f.txt\\\", oops}\"}},"
		"{\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"path\\\":\\\"f.txt\\\"}\"}}"
		"]}}]}");
	E.ai_auto_approve = was_auto;
	ck(ran == 3, "all three calls run, each once (one with no id ran twice)");
	ck(fd.message_count == 4, "one assistant turn and three tool results are kept");
	const char *turn = fd.message_count ? fd.messages[0].content : NULL;
	ckstr(turn, "\"name\":\"unknown_tool\"", "a name that is not a name goes back as unknown_tool");
	cknot(turn, "test_tally", "and the shell command is not sent back as one");
	ckstr(turn, "\"id\":\"c2\",\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{}\"}",
	      "arguments that are not JSON go back as {}");
	ckstr(turn, "\"arguments\":\"{\\\"path\\\":\\\"f.txt\\\"}\"", "good arguments go back as they came");
	ckstr(turn, "\"id\":\"call_2\"", "a call with no id gets one");
	ck(fd.message_count == 4 && strstr(fd.messages[3].content, "\"tool_call_id\":\"call_2\""), "and its result answers that id");
	ck(fd.message_count == 4 && strstr(fd.messages[2].content, "BETA"), "the call with broken arguments still ran (read what it could)");
	/* 12-23: stopped, what is left of a reply does not run; each call still gets its answer,
	   since a chat with one missing is refused */
	int had = fd.message_count;
	E.ai_auto_approve = 1;
	E.interrupt = 1;
	ran = hkFnToolExecAll(&fd,
		"{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":null,\"tool_calls\":["
		"{\"id\":\"s1\",\"type\":\"function\",\"function\":{\"name\":\"write_file\",\"arguments\":\"{\\\"path\\\":\\\"late.txt\\\",\\\"content\\\":\\\"x\\\"}\"}},"
		"{\"id\":\"s2\",\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"path\\\":\\\"f.txt\\\"}\"}}"
		"]}}]}");
	E.interrupt = 0;
	E.ai_auto_approve = was_auto;
	ck(access("late.txt", F_OK) != 0, "after a stop a call left in the reply writes nothing");
	ck(ran == 2 && fd.message_count == had + 3, "and both calls are answered");
	for (int i = had + 1; i < fd.message_count; i++) ckstr(fd.messages[i].content, "not run: the user stopped", "each with what became of it");
	E.ai_provider_type = AI_PROVIDER_OPENAI;
	char *wire = aiBuildMessagesJson(&fd, 0, 0);
	ck(wire && hkJsonSkip(wire, 0) && !*hkJsonSkip(wire, 0), "the request built from them is valid JSON");
	free(wire);
	/* the same turn for ChatGPT's Responses API (12-03: GPT stopped after every
	   step while its tools went as text): a function_call per call, each answered
	   by a function_call_output with its call_id, the arguments as they came */
	aiPushMessageRaw(&fd, "assistant", "\"content\":\"Reading it now.\",\"tool_calls\":[{\"id\":\"c9\","
		"\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"path\\\":\\\"a\\\\\\\"b\\\"}\"}}]", 2);
	aiPushMessageRaw(&fd, "tool", "\"tool_call_id\":\"c9\",\"content\":\"line1\\nline2\"", 2);
	wire = aiBuildMessagesJson(&fd, 1, 0);
	ck(wire && hkJsonSkip(wire, 0) && !*hkJsonSkip(wire, 0), "the Responses input built from them is valid JSON");
	cknot(wire, "\"tool_calls\"", "no chat-completions tool_calls in the Responses input");
	cknot(wire, "\"role\":\"tool\"", "and no tool role");
	ckstr(wire, "{\"type\":\"function_call\",\"call_id\":\"c2\",\"name\":\"read_file\",\"arguments\":\"{}\"}",
	      "a call goes as a function_call item");
	ckstr(wire, "{\"type\":\"function_call_output\",\"call_id\":\"call_2\",\"output\":\"",
	      "its result as a function_call_output with the same id");
	ckstr(wire, "{\"role\":\"assistant\",\"content\":\"Reading it now.\"},{\"type\":\"function_call\",\"call_id\":\"c9\"",
	      "the words before a call come first, then the call");
	ckstr(wire, "\"arguments\":\"{\\\"path\\\":\\\"a\\\\\\\"b\\\"}\"", "arguments with a quote and a backslash pass untouched");
	ckstr(wire, "\"output\":\"line1\\nline2\"}", "and a result's newline stays escaped");
	free(wire);
	E.ai_provider_type = AI_PROVIDER_NONE;
	for (int i = 0; i < fd.message_count; i++) { free(fd.messages[i].role); free(fd.messages[i].content); }
	free(fd.messages); free(fd.system_prompt);
	pthread_mutex_destroy(&fd.lock);
	E.ai_auto_approve = 1;
	char *garb = hkExecTool("run_shell", "{\"cmd\":\"printf 'a\\\\246\\\\216b \\\\303\\\\251'\"}");
	E.ai_auto_approve = was_auto;
	ckstr(garb, "a??b \xc3\xa9", "a tool's bytes that are not UTF-8 come back as ?, real UTF-8 kept");
	free(garb);
	ck(hkJsonObjectOk("{\"a\":[1,-2.5e3,true,null,{\"b\":\"\\u00e9\\n\"}]}") && !hkJsonObjectOk("{\"a\":1,}")
	   && !hkJsonObjectOk("{\"a\" 1}") && !hkJsonObjectOk("{} x") && !hkJsonObjectOk("[1]") && !hkJsonObjectOk("{\"a\":01}"),
	   "the strict JSON check takes JSON and nothing else");

	/* several hakos on one chat: a page tells their replies apart by "by" */
	{
		char was[sizeof hk_agent_name];
		memcpy(was, hk_agent_name, sizeof was);
		snprintf(hk_agent_name, sizeof hk_agent_name, "sho2");
		E.pipe_mode = 1;
		io_redirect("/dev/null", outp);
		clPipeEmitMsg("ai", "hello");
		clPipeEmitMsg("user", "hi");
		io_restore();
		E.pipe_mode = 0;
		char *o = hkReadFileAll(outp, 10000);
		ckstr(o, "{\"type\":\"message\",\"role\":\"ai\",\"by\":\"sho2\",\"text\":\"hello\",", "a reply names the hako that gave it");
		ckstr(o, "{\"type\":\"message\",\"role\":\"user\",\"text\":\"hi\",", "a line typed here does not");
		ckstr(o, "\"text\":\"hi\",\"at\":1", "and each says when it was said (12-06: a page marks a long gap)");
		free(o);
		/* and which provider and model wrote it (12-04: drawn later, a reply wore the one on now) */
		int pt = E.ai_provider_type; char *pm = E.ai_model;
		E.ai_provider_type = AI_PROVIDER_MITHRAEUM; E.ai_model = "hako-sho";
		E.pipe_mode = 1;
		io_redirect("/dev/null", outp);
		clPipeEmitMsg("ai", "tagged");
		io_restore();
		E.pipe_mode = 0;
		E.ai_provider_type = pt; E.ai_model = pm;
		o = hkReadFileAll(outp, 10000);
		ckstr(o, "{\"type\":\"message\",\"role\":\"ai\",\"by\":\"sho2\",\"provider\":\"mithraeum\",\"model\":\"hako-sho\",\"text\":\"tagged\",",
		      "a reply says the provider and model that wrote it");
		free(o);
		memcpy(hk_agent_name, was, sizeof was);
#if HK_ATTACH
		long at = HS.ring_next;
		hkPeerEmit("ai", "koi", "", "two \"lines\"\nhere");
		hkPeerEmit("user", "koi", "sho2", "q");
		ck(HS.ring_next == at + 2 && !strcmp(HS.ring[at % HS_RING], "{\"type\":\"message\",\"role\":\"ai\",\"by\":\"koi\",\"text\":\"two \\\"lines\\\"\\nhere\"}"),
		   "another hako's reply goes to a linked page as theirs, whole");
		ck(HS.ring_next == at + 2 && !strcmp(HS.ring[(at + 1) % HS_RING], "{\"type\":\"message\",\"role\":\"user\",\"by\":\"koi\",\"to\":\"sho2\",\"text\":\"q\"}"),
		   "and a question there says who it was for");
		/* 11-28 (the user): what was said before :remote on reaches a page's first look */
		{
			char *hl[] = { "fix the frost", "Sure.", "", "Done, beds cover now.", "remote: on", ":remote on", "\001C{}" };
			unsigned char hr[] = { HK_ROLE_USER, HK_ROLE_AI, HK_ROLE_AI, HK_ROLE_AI, HK_ROLE_SYSTEM, HK_ROLE_USER, HK_ROLE_AI };
			aiData sd; memset(&sd, 0, sizeof sd);
			sd.history = hl; sd.history_role = hr; sd.history_count = 7;
			at = HS.ring_next;
			hsSeedRing(&sd);
			ck(HS.ring_next == at + 3
			   && !strcmp(HS.ring[at % HS_RING], "{\"type\":\"message\",\"role\":\"user\",\"text\":\"fix the frost\"}")
			   && !strcmp(HS.ring[(at + 1) % HS_RING], "{\"type\":\"message\",\"role\":\"ai\",\"text\":\"Sure.\\n\\nDone, beds cover now.\"}")
			   && !strcmp(HS.ring[(at + 2) % HS_RING], "{\"type\":\"done\"}"),
			   "remote on: the chat so far goes to the page's ring, a line and its whole reply, a notice, a command and a tool row left out");
			sd.streaming = 1; sd.history_count = 2;
			at = HS.ring_next;
			hsSeedRing(&sd);
			ck(HS.ring_next == at + 2, "remote on mid-turn: the turn still running is not closed for it");
		}
#endif
	}

	/* a steer joins the tool results' own user message, so no provider sees two user turns */
	{
		aiData sd;
		memset(&sd, 0, sizeof sd);
		clInitAI(&sd);
		int pm = E.pipe_mode; E.pipe_mode = 0;
		hkSteerOpen();
		aiPushMessageRaw(&sd, "user", "[{\"type\":\"tool_result\",\"tool_use_id\":\"t1\",\"content\":\"ok\"}]", 1);
		ck(hkSteerPush("use \"tabs\"") && hkSteerPush("and test it"), "an open turn takes steers");
		hkSteerInto(&sd);
		const char *c = sd.messages[0].content;
		ck(sd.message_count == 1 && c[0] == '[' && hkJsonSkip(c, 0) && !*hkJsonSkip(c, 0),
		   "anthropic: still one user message, still a JSON array");
		ckstr(c, ",{\"type\":\"text\",\"text\":\"(sent while you were working) use \\\"tabs\\\"\\n\\nand test it\"}]",
		      "with the steers as a text block after the results, joined");
		aiPushMessage(&sd, "user", "<observation>done</observation>");
		hkSteerPush("PROSE");
		hkSteerInto(&sd);
		ck(sd.message_count == 2 && !strcmp(sd.messages[1].content, "<observation>done</observation>\n\n(sent while you were working) PROSE"),
		   "a prose round's results get it on the end");
		aiPushMessageRaw(&sd, "tool", "\"tool_call_id\":\"c1\",\"content\":\"ok\"", 2);
		hkSteerPush("OPENAI");
		hkSteerInto(&sd);
		ck(sd.message_count == 4 && !strcmp(sd.messages[3].role, "user") && !strcmp(sd.messages[3].content, "(sent while you were working) OPENAI"),
		   "after a tool message it is a user message of its own");
		hkSteerInto(&sd);
		ck(sd.message_count == 4, "nothing waiting adds nothing");
		free(hkSteerTake(1));
		ck(!hkSteerPush("late"), "a closed turn refuses one, so it becomes the next prompt");
		E.pipe_mode = pm;
		for (int i = 0; i < sd.message_count; i++) { free(sd.messages[i].role); free(sd.messages[i].content); }
		free(sd.messages); free(sd.system_prompt);
		pthread_mutex_destroy(&sd.lock);
	}

	if (chdir("/tmp") == 0) { snprintf(cmd, sizeof(cmd), "rm -rf %s", root); if (system(cmd)) {} }
}

/* --- OpenAI-compatible SSE: eleven of the thirteen providers speak this and
   none of them streamed before v0.2.4. The deltas must rebuild into exactly the
   body shape the non-streaming path already parses. --- */
static void sse_tests(void) {
	/* plain prose, arriving in pieces */
	hkSseAcc a;
	memset(&a, 0, sizeof(a));
	const char *prose[] = {
		"data: {\"choices\":[{\"index\":0,\"delta\":{\"role\":\"assistant\",\"content\":null}}]}",
		"data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"Hel\"}}]}",
		"data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"lo \\\"you\\\"\"}}]}",
		"data: {\"choices\":[{\"index\":0,\"delta\":{}}],\"usage\":{\"prompt_tokens\":11,\"completion_tokens\":4}}",
		"data: [DONE]",
		NULL
	};
	char *seen = NULL; size_t sl = 0, sc = 0;
	for (int i = 0; prose[i]; i++) {
		char *c = hkSseFeed(&a, prose[i]);
		if (c) { hkSbAdd(&seen, &sl, &sc, c, strlen(c)); free(c); }
	}
	ck(a.done == 1, "sse sees [DONE]");
	ckstr(seen, "Hello \"you\"", "sse yields live text unescaped");
	char *body = hkSseFinish(&a);
	ckstr(body, "\"content\":\"Hello \\\"you\\\"\"", "sse re-escapes text for the rebuilt body");
	ckstr(body, "\"finish_reason\":\"stop\"", "sse marks a plain answer as stop");
	ckstr(body, "\"prompt_tokens\":11", "sse keeps usage");
	int api_err;
	char *extracted = aiExtractResponse(body, AI_PROVIDER_OPENAI, &api_err);
	ckstr(extracted, "Hello \"you\"", "the existing extractor reads the rebuilt body");
	ck(!api_err, "an answer is not an api error");
	free(extracted);
	/* groq's 401: was stored as the model's answer and reported ok */
	extracted = aiExtractResponse("{\"error\":{\"message\":\"Invalid API Key\",\"code\":\"invalid_api_key\"}}",
	                              AI_PROVIDER_OPENAI, &api_err);
	ck(api_err, "a provider error body is flagged as an error");
	free(extracted); free(body); free(seen); hkSseFree(&a);

	/* a tool call, with arguments split across chunks the way they really arrive */
	memset(&a, 0, sizeof(a));
	const char *calls[] = {
		"data: {\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_ab\",\"type\":\"function\",\"function\":{\"name\":\"grep\",\"arguments\":\"\"}}]}}]}",
		"data: {\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\"{\\\"pat\"}}]}}]}",
		"data: {\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\"tern\\\":\\\"hkWalk\\\"}\"}}]}}]}",
		"data: [DONE]",
		NULL
	};
	for (int i = 0; calls[i]; i++) { char *c = hkSseFeed(&a, calls[i]); free(c); }
	ck(a.call_count == 1, "sse tracks one tool call");
	body = hkSseFinish(&a);
	ckstr(body, "\"tool_calls\":[", "rebuilt body has a tool_calls array");
	ckstr(body, "\"name\":\"grep\"", "tool name survives");
	ckstr(body, "\"id\":\"call_ab\"", "tool id survives");
	ckstr(body, "{\\\"pattern\\\":\\\"hkWalk\\\"}", "argument fragments concatenate correctly");
	ckstr(body, "\"finish_reason\":\"tool_calls\"", "a tool turn is marked as such");
	free(body); hkSseFree(&a);

	/* two parallel calls must not collapse into one: the choice's own "index"
	   is 0 for both, so the index has to be read from inside tool_calls */
	memset(&a, 0, sizeof(a));
	hkSseFeed(&a, "data: {\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"c0\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{}\"}}]}}]}");
	hkSseFeed(&a, "data: {\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":1,\"id\":\"c1\",\"function\":{\"name\":\"list_dir\",\"arguments\":\"{}\"}}]}}]}");
	ck(a.call_count == 2, "two parallel tool calls stay separate");
	body = hkSseFinish(&a);
	ckstr(body, "read_file", "first parallel call kept");
	ckstr(body, "list_dir",  "second parallel call kept");
	free(body); hkSseFree(&a);

	/* Anthropic's events with its own tools: put back as the body a whole reply has. The content
	   array goes back to the server with the next request, a thought with its signature (12-24) */
	memset(&a, 0, sizeof(a));
	a.anthropic = 1;
	const char *events[] = {
		"event: message_start",
		"data: {\"type\":\"message_start\",\"message\":{\"id\":\"msg_1\",\"type\":\"message\",\"role\":\"assistant\",\"content\":[],\"stop_reason\":null,\"usage\":{\"input_tokens\":120,\"cache_creation_input_tokens\":7,\"cache_read_input_tokens\":4000,\"output_tokens\":2}}}",
		"data: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"\"}}",
		"data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"thinking_delta\",\"thinking\":\"they said \\\"go\\\", \"}}",
		"data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"thinking_delta\",\"thinking\":\"so go\"}}",
		"data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"signature_delta\",\"signature\":\"FAKEsig+/=\"}}",
		"data: {\"type\":\"content_block_stop\",\"index\":0}",
		"data: {\"type\":\"content_block_start\",\"index\":1,\"content_block\":{\"type\":\"redacted_thinking\",\"data\":\"FAKEhidden\"}}",
		"data: {\"type\":\"content_block_stop\",\"index\":1}",
		"data: {\"type\": \"ping\"}",
		"data: {\"type\":\"content_block_start\",\"index\":2,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}",
		"data: {\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"text_delta\",\"text\":\"\\n\"}}",
		"data: {\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"text_delta\",\"text\":\"I look in C:\\\\te\"}}",
		"data: {\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"text_delta\",\"text\":\"mp.\"}}",
		"data: {\"type\":\"content_block_stop\",\"index\":2}",
		"data: {\"type\":\"content_block_start\",\"index\":3,\"content_block\":{\"type\":\"tool_use\",\"id\":\"toolu_1\",\"name\":\"read_file\",\"input\":{}}}",
		"data: {\"type\":\"content_block_delta\",\"index\":3,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"\"}}",
		"data: {\"type\":\"content_block_delta\",\"index\":3,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"pa\"}}",
		"data: {\"type\":\"content_block_delta\",\"index\":3,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"th\\\": \\\"a \\\\\\\"b\\\\\\\".txt\\\"}\"}}",
		"data: {\"type\":\"content_block_stop\",\"index\":3}",
		"data: {\"type\":\"content_block_start\",\"index\":4,\"content_block\":{\"type\":\"tool_use\",\"id\":\"toolu_2\",\"name\":\"todo\",\"input\":{}}}",
		"data: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"tool_use\",\"stop_sequence\":null},\"usage\":{\"output_tokens\":89}}",
		"data: {\"type\":\"message_stop\"}",
		NULL
	};
	seen = NULL; sl = sc = 0;
	int writing = 0;
	for (int i = 0; events[i]; i++) {
		char *c = hkSseFeed(&a, events[i]);
		if (c) { hkSbAdd(&seen, &sl, &sc, c, strlen(c)); free(c); }
		if (a.block == 'c') writing++;
	}
	ck(seen && !strcmp(seen, "I look in C:\\temp."), "claude's events: the words as they come, no blank line before them");
	ck(writing == 7, "claude's events: a call being written is known");
	body = hkSseFinish(&a);
	ck(body && hkJsonObjectOk(body), "claude's events: the body put back together is valid JSON");
	char *arr = hkExtractRawJsonArray(body, "content");
	ck(arr && !strcmp(arr, "[{\"type\":\"thinking\",\"thinking\":\"they said \\\"go\\\", so go\",\"signature\":\"FAKEsig+/=\"},"
	                       "{\"type\":\"redacted_thinking\",\"data\":\"FAKEhidden\"},"
	                       "{\"type\":\"text\",\"text\":\"\\nI look in C:\\\\temp.\"},"
	                       "{\"type\":\"tool_use\",\"id\":\"toolu_1\",\"name\":\"read_file\",\"input\":{\"path\": \"a \\\"b\\\".txt\"}},"
	                       "{\"type\":\"tool_use\",\"id\":\"toolu_2\",\"name\":\"todo\",\"input\":{}}]"),
	   "claude's events: every block as it came, a thought with its signature, a call without arguments as {}");
	ckstr(body, "\"stop_reason\":\"tool_use\"", "claude's events: why it stopped");
	{
		aiData d;
		memset(&d, 0, sizeof(d));
		hkUpdateUsage(&d, body);
		ck(d.last_in_tokens == 4127 && d.last_out_tokens == 89 && d.total_cache_read == 4000 && d.total_cache_write == 7,
		   "claude's events: what it used, counted as a whole reply's, the cached part too");
	}
	extracted = aiExtractResponse(body, AI_PROVIDER_ANTHROPIC, &api_err);
	ck(extracted && !strcmp(extracted, "\nI look in C:\\temp.") && !api_err, "claude's events: the turn reads the words from it");
	free(extracted); free(arr); free(body); free(seen); hkSseFree(&a);

	/* an error can come inside the stream: alone it is the reply, after some words it says why they end */
	memset(&a, 0, sizeof(a));
	a.anthropic = 1;
	free(hkSseFeed(&a, "data: {\"type\":\"message_start\",\"message\":{\"content\":[],\"usage\":{\"input_tokens\":5,\"output_tokens\":1}}}"));
	free(hkSseFeed(&a, "data: {\"type\": \"error\", \"error\": {\"type\": \"overloaded_error\", \"message\": \"Overloaded\"}}"));
	body = hkSseFinish(&a);
	extracted = aiExtractResponse(body, AI_PROVIDER_ANTHROPIC, &api_err);
	ck(api_err && extracted && strstr(extracted, "Overloaded"), "claude's events: an error with nothing before it is an api error");
	free(extracted); free(body); hkSseFree(&a);
	memset(&a, 0, sizeof(a));
	a.anthropic = 1;
	free(hkSseFeed(&a, "data: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}"));
	free(hkSseFeed(&a, "data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"half\"}}"));
	free(hkSseFeed(&a, "data: {\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overloaded\"}}"));
	body = hkSseFinish(&a);
	ck(body && strstr(body, "[{\"type\":\"text\",\"text\":\"half\"}],\"stop_reason\":null") && a.error && !a.stop,
	   "claude's events: words and then an error keep the words, and no reason to have stopped");
	free(body); hkSseFree(&a);

	/* a call broken off, and a text block of nothing: neither may go back to the server like that */
	memset(&a, 0, sizeof(a));
	a.anthropic = 1;
	free(hkSseFeed(&a, "data: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}"));
	free(hkSseFeed(&a, "data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"\\n\\n\"}}"));
	free(hkSseFeed(&a, "data: {\"type\":\"content_block_start\",\"index\":1,\"content_block\":{\"type\":\"tool_use\",\"id\":\"t\",\"name\":\"write_file\",\"input\":{}}}"));
	free(hkSseFeed(&a, "data: {\"type\":\"content_block_delta\",\"index\":1,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"path\\\": \\\"a\"}}"));
	body = hkSseFinish(&a);
	ck(body && strstr(body, "{\"content\":[{\"type\":\"tool_use\",\"id\":\"t\",\"name\":\"write_file\",\"input\":{}}],"),
	   "claude's events: broken arguments are {}, an empty text block is left out");
	free(body); hkSseFree(&a);
}

/* --- a long session: folds inside a tool turn, folds of folds, what they keep --- */
static void long_msg_free(aiData *d) {
	for (int i = 0; i < d->message_count; i++) { free(d->messages[i].role); free(d->messages[i].content); }
	free(d->messages); free(d->system_prompt);
	pthread_mutex_destroy(&d->lock);
}

/* 12-24: with a Claude API key a trusted folder's replies came whole, all at once at the end; and
   with tools as text (:toolmode prose) the request streamed while the reply was read as a whole one */
static void claude_key_tests(void) {
	char tmpl[] = "/tmp/hakokeyXXXXXX", cwd[PATH_MAX], cmd[256];
	char *dir = mkdtemp(tmpl);
	if (!dir || !getcwd(cwd, sizeof cwd)) { printf("FAIL claude key mkdtemp\n"); fails++; return; }
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	setenv("HOME", dir, 1);
	snprintf(cmd, sizeof cmd, "mkdir -p %s/work", dir);
	if (system(cmd)) {}
	snprintf(cmd, sizeof cmd, "%s/work", dir);
	if (chdir(cmd)) {}
	hkGrantProjectTrust();
	int was_t = E.ai_provider_type, was_s = E.ai_stream, was_e = E.ai_tools_enabled, was_m = E.ai_toolmode, was_max = E.ai_max_tokens;
	char *was_o = E.ai_oauth_provider, *was_ep = E.ai_endpoint, *was_mo = E.ai_model, *was_k = E.ai_api_key;
	E.ai_provider_type = AI_PROVIDER_ANTHROPIC; E.ai_oauth_provider = NULL; E.ai_endpoint = NULL; E.ai_max_tokens = 0;
	E.ai_model = "claude-opus-5-5"; E.ai_api_key = strdup("sk-FAKE-test"); E.ai_tools_enabled = 1;
	aiData d;
	memset(&d, 0, sizeof(d));
	pthread_mutex_init(&d.lock, NULL);
	aiPushMessage(&d, "user", "read the files");
	hkReqParts rp;
	int was_c = E.ai_prompt_cache;
	E.ai_stream = 1; E.ai_toolmode = 0; E.ai_prompt_cache = 1;
	ck(hkProjectTrusted() && aiBuildRequest(&d, AI_PROVIDER_ANTHROPIC, &rp) == 0, "claude key: a request in a trusted folder builds");
	ck(rp.stream && rp.native && strstr(rp.body, "\"tools\":[") && strstr(rp.body, "\"stream\":true") && strstr(rp.body, "\"max_tokens\":32000"),
	   "claude key: a trusted folder's replies stream, tools and all, with room for a long one");
	ckstr(rp.body, "\"max_tokens\":32000,\"cache_control\":{\"type\":\"ephemeral\"},", "claude key: the request asks for the chat to be kept, not the prompt alone (12-26)");
	ck(hkJsonSkip(rp.body, 0) && !*hkJsonSkip(rp.body, 0), "claude key: and is whole JSON");
	ckstr(rp.headers, "text/event-stream", "claude key: and the headers ask for it");
	free(rp.url); free(rp.headers); free(rp.body);
	E.ai_toolmode = 1;
	ck(aiBuildRequest(&d, AI_PROVIDER_ANTHROPIC, &rp) == 0, "claude key: with tools as text it builds");
	ck(rp.stream && !rp.native && strstr(rp.body, "\"stream\":true") && !strstr(rp.body, "\"tools\":["),
	   "claude key: tools as text stream too, and are read as they are asked for");
	ckstr(rp.body, "\"max_tokens\":32000,\"cache_control\":", "claude key: tools as text: kept too");
	free(rp.url); free(rp.headers); free(rp.body);
	E.ai_prompt_cache = 0;
	ck(aiBuildRequest(&d, AI_PROVIDER_ANTHROPIC, &rp) == 0 && !strstr(rp.body, "cache_control"), "claude key: prompt_cache=0 asks for nothing");
	E.ai_prompt_cache = was_c;
	free(rp.url); free(rp.headers); free(rp.body);
	/* a sign-in to another provider in the middle of a chat with tools (12-26) */
	aiPushMessageRaw(&d, "assistant", "[{\"type\":\"text\",\"text\":\"I look first.\"},{\"type\":\"tool_use\",\"id\":\"t1\",\"name\":\"list_dir\",\"input\":{}}]", 1);
	aiPushMessageRaw(&d, "user", "[{\"type\":\"tool_result\",\"tool_use_id\":\"t1\",\"content\":\"a.txt\"},{\"type\":\"text\",\"text\":\"(sent while you were working) and b\"}]", 1);
	aiPushMessage(&d, "assistant", "One file.");
	ck(aiBuildRequest(&d, AI_PROVIDER_ANTHROPIC, &rp) == 0 && strstr(rp.body, "tool_use_id"), "another provider: Claude itself gets its tool turns as they were");
	free(rp.url); free(rp.headers); free(rp.body);
	ck(aiBuildRequest(&d, AI_PROVIDER_OPENAI, &rp) == 0 && !strstr(rp.body, "tool_use") && !strstr(rp.body, "tool_result"), "another provider: none in Claude's shape goes to an OpenAI host");
	ckstr(rp.body, "{\"role\":\"assistant\",\"content\":\"I look first.\"},{\"role\":\"user\",\"content\":\"(sent while you were working) and b\"}", "another provider: what was said stays, by who said it");
	free(rp.url); free(rp.headers); free(rp.body);
	aiPushMessageRaw(&d, "assistant", "\"content\":null,\"tool_calls\":[{\"id\":\"c1\",\"type\":\"function\",\"function\":{\"name\":\"list_dir\",\"arguments\":\"{}\"}}]", 2);
	aiPushMessageRaw(&d, "tool", "\"tool_call_id\":\"c1\",\"content\":\"a.txt\"", 2);
	ck(aiBuildRequest(&d, AI_PROVIDER_ANTHROPIC, &rp) == 0 && !strstr(rp.body, "tool_calls") && !strstr(rp.body, "\"role\":\"tool\""), "another provider: nor an OpenAI one's to Claude");
	free(rp.url); free(rp.headers); free(rp.body);
	E.ai_stream = 0; E.ai_toolmode = 0;
	ck(aiBuildRequest(&d, AI_PROVIDER_ANTHROPIC, &rp) == 0, "claude key: with ai_stream off it builds");
	ck(!rp.stream && !strstr(rp.body, "\"stream\"") && strstr(rp.body, "\"max_tokens\":16000"), "claude key: ai_stream=0 still asks for a whole reply");
	free(rp.url); free(rp.headers); free(rp.body); free(E.ai_api_key);
	E.ai_provider_type = was_t; E.ai_stream = was_s; E.ai_tools_enabled = was_e; E.ai_toolmode = was_m; E.ai_max_tokens = was_max;
	E.ai_oauth_provider = was_o; E.ai_endpoint = was_ep; E.ai_model = was_mo; E.ai_api_key = was_k;
	long_msg_free(&d);
	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	if (chdir(cwd)) {}
	snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
	if (system(cmd)) {}
}

/* 11-23: the plan's usage, read from what each reply's headers say (Claude's ring). */
static void limits_tests(void) {
	char *pw = E.ai_oauth_provider; E.ai_oauth_provider = "anthropic";
	hk_lim_who[0] = '\0';
	long now = hk_time_unix();
	char h[1024];
	snprintf(h, sizeof h, "HTTP/2 200\r\nanthropic-ratelimit-unified-status: allowed\r\n"
	         "anthropic-ratelimit-unified-5h-utilization: 0.31\r\nanthropic-ratelimit-unified-5h-reset: %ld\r\n"
	         "Anthropic-RateLimit-Unified-7d-Utilization: 0.05\r\nanthropic-ratelimit-unified-7d-reset: %ld\r\n"
	         "content-type: text/event-stream\r\n\r\n", now + 7200, now + 400000);
	hkLimitsFromHeaders(h);
	int m = hkLimMain();
	ck(hk_lim_n == 2 && m >= 0 && !strcmp(hk_lim[m].name, "5h") && hk_lim[m].pct == 31 && hk_lim[m].reset == now + 7200,
	   "limits: a Claude plan's week at 5% leads with the 5 hours");
	snprintf(h, sizeof h, "anthropic-ratelimit-unified-5h-utilization: 0.12\r\nanthropic-ratelimit-unified-7d-utilization: 0.93\r\n");
	hkLimitsFromHeaders(h);
	m = hkLimMain();
	ck(hk_lim_n == 2 && m >= 0 && !strcmp(hk_lim[m].name, "week") && hkLimPct(m) == 93, "limits: a week nearly gone leads instead");
	hk_lim_dirty = 0;
	hkLimitsFromHeaders("anthropic-ratelimit-unified-5h-utilization: 0.12\r\n");
	ck(!hk_lim_dirty, "limits: the same numbers again tell the front ends nothing new");
	char *j = NULL; size_t jl = 0, jc = 0;
	hkLimitsJson(&j, &jl, &jc);
	ck(j && strstr(j, "\"limits\":{\"main\":1,") && strstr(j, "{\"name\":\"week\",\"pct\":93,"), "limits: the state carries the headline and every window");
	free(j);
	E.ai_oauth_provider = "chatgpt";
	hkLimitsFromHeaders("x-codex-primary-used-percent: 40\r\nx-codex-primary-window-minutes: 300\r\n"
	                    "x-codex-primary-reset-after-seconds: 600\r\nx-codex-secondary-used-percent: 12.6\r\n"
	                    "x-codex-secondary-window-minutes: 10080\r\n");
	m = hkLimMain();
	ck(hk_lim_n == 2 && !strcmp(hk_lim[0].name, "5h") && !strcmp(hk_lim[1].name, "week") && hk_lim[1].pct == 13
	   && m == 0 && hk_lim[0].reset >= now + 600, "limits: ChatGPT's two windows, named by their length, another sign-in's numbers gone");
	E.ai_oauth_provider = NULL;
	hkLimitsFromHeaders("x-ratelimit-limit-requests: 500\r\nx-ratelimit-remaining-requests: 499\r\nx-ratelimit-reset-requests: 120ms\r\n"
	                    "x-ratelimit-limit-tokens: 30000\r\nx-ratelimit-remaining-tokens: 15000\r\nx-ratelimit-reset-tokens: 6m0s\r\n"
	                    "anthropic-ratelimit-input-tokens-limit: 1000\r\nanthropic-ratelimit-input-tokens-remaining: 750\r\n"
	                    "anthropic-ratelimit-input-tokens-reset: 2030-01-01T00:00:00Z\r\n");
	m = hkLimMain();
	int in = -1;
	for (int i = 0; i < hk_lim_n; i++) if (!strcmp(hk_lim[i].name, "in tok")) in = i;
	ck(m >= 0 && !strcmp(hk_lim[m].name, "tok") && hk_lim[m].pct == 50 && hk_lim[m].reset >= now + 359,
	   "limits: an API key's rate ceilings, the fullest leads");
	ck(in >= 0 && hk_lim[in].pct == 25 && hk_lim[in].reset == 1893456000L, "limits: an ISO reset time is read as UTC");
	ck(hkLimReset("1893456000") == 1893456000L && hkLimReset("2030-01-01T02:00:00+02:00") == 1893456000L
	   && hkLimReset("1h") >= now + 3600, "limits: resets as unix time, an offset, a duration");
	hkLimitsFromHeaders("x-ratelimit-limit-requests: 60\r\nx-ratelimit-remaining-requests: 12\r\nx-ratelimit-reset-requests: 20s\r\n");
	m = hkLimMain();
	ck(m >= 0 && !strcmp(hk_lim[m].name, "tok"), "limits: a per-minute ceiling at 80% does not lead");
	hk_lim[m].reset = now - 1;
	ck(hkLimPct(m) == 0, "limits: a window past its reset reads empty");
	hk_lim_bar = 1;
	char bar[64]; hkLimBar(bar, sizeof bar);
	ck(strstr(bar, "%") != NULL, "limits: usage_bar=1 puts the headline in the bar");
	hk_lim_bar = 0; hkLimBar(bar, sizeof bar);
	ck(!*bar, "limits: off by default in the terminal");
	hk_lim_who[0] = '\0'; hk_lim_n = 0; hk_lim_note[0] = '\0';
	E.ai_oauth_provider = pw;
}

/* A process started while a model stream is open must not keep that stream's pipe:
   hanging up at a tool call then waits on a curl that never gets SIGPIPE. `:remote on`
   in the middle of a turn hung that way, for good, behind an idle looking bar. */
static void stream_pipe_tests(void) {
#if !defined(_WIN32) && !defined(HAKO_WASM)
	/* 11-19: a local model's "<to" showed on the page as reply text before its tool call did */
	ck(hkTagSafe("ok <to", 6) == 3 && hkTagSafe("<", 1) == 0 && hkTagSafe("a<b", 3) == 3 && hkTagSafe("x < 3", 5) == 5
	   && hkTagSafe("plain", 5) == 5 && hkTagSafe("<observ", 7) == 0, "stream: the start of a tool tag is held back, any other < shows");
	/* the browser build's local turn, answered by the host app's engine (iOS links
	   it in) with the pipe's own R or E frame */
	{
		char *eng = NULL, *r = hkHakmReply("R5\nhello", &eng);
		ck(r && !strcmp(r, "hello") && !eng, "host engine: an R frame is the reply");
		free(r);
		r = hkHakmReply("R3\nhello", &eng);
		ck(r && !strcmp(r, "hel") && !eng, "host engine: the reply stops at R's length");
		free(r);
		r = hkHakmReply("R9\nhi", &eng);
		ck(r && !strcmp(r, "hi") && !eng, "host engine: a short body is what came, not a crash");
		free(r);
		r = hkHakmReply("\n\n\nR2\nok", &eng);
		ck(r && !strcmp(r, "ok") && !eng, "host engine: newlines that kept a slow turn alive come before the frame");
		free(r);
		r = hkHakmReply("R0\n", &eng);
		ck(r && !*r && !eng, "host engine: an empty reply is still a reply");
		free(r);
		r = hkHakmReply("E39\nconversation exceeds the context window", &eng);
		ck(!r && eng && !strcmp(eng, "Error: hakm: conversation exceeds the context window"),
		   "host engine: an E frame reads as the engine's error, so the trim retry still sees it");
		free(eng); eng = NULL;
		r = hkHakmReply("{\"error\":{\"message\":\"Load failed\"}}", &eng);
		ck(!r && eng && strstr(eng, "no local engine answered"), "host engine: none to answer (a plain browser) says so");
		free(eng); eng = NULL;
		r = hkHakmReply(NULL, &eng);
		ck(!r && eng && strstr(eng, "no local engine answered"), "host engine: no reply at all says so too");
		free(eng); eng = NULL;
		r = hkHakmReply("X5\nhello", &eng);
		ck(!r && eng, "host engine: a frame of another kind is no answer");
		free(eng);
	}
	/* 11-20: :remote on went off after two hours with no request, and the user checks in later than that */
	{
		char *was = getenv("HAKO_REMOTE_IDLE") ? strdup(getenv("HAKO_REMOTE_IDLE")) : NULL;
		long rc = hk_remote_idle;
		unsetenv("HAKO_REMOTE_IDLE"); hk_remote_idle = -1;
		ck(hsIdleMinutes(1) == 0 && hsIdleMinutes(0) == 120, "remote: :remote on never idles off by itself, --serve --token after two hours");
		hk_remote_idle = 600;
		ck(hsIdleMinutes(1) == 600 && hsIdleMinutes(0) == 600, "remote: remote_idle in the rc sets both");
		setenv("HAKO_REMOTE_IDLE", "0", 1);
		ck(hsIdleMinutes(0) == 0, "remote: HAKO_REMOTE_IDLE=0 wins, never");
		ck(hkRcProjectDenied(hk_rc, "remote_idle"), "remote: a cloned repo's .hakorc cannot keep this computer reachable");
		/* 11-21: a sign-in started from the phone opened this desk's browser and put its code on this desk's clipboard */
		hs_attached = 1; hk_cmd_from_device = 1;
		ck(!HK_DESK_ACTIONS_OK() && hkClipCopy("FAKE-device-code") == 0, "remote: a phone's command never opens this desk's browser or writes its clipboard");
		hk_cmd_from_device = 0;
		ck(HK_DESK_ACTIONS_OK(), "remote: a command typed here still may");
		/* 11-23: an answer to an ask that already gave up stayed in memory until the next ask */
		HS.input_waiting = 0; HS.input_ready = 0; HS.input[0] = '\0';
		ck(hsInputSet("sk-FAKE-too-late") == 0 && HS.input[0] == '\0', "remote: an answer with nothing asking is dropped, not kept");
		HS.input_waiting = 1;
		ck(hsInputSet("sk-FAKE-on-time") == 1 && HS.input_ready, "remote: an answer to a live ask is taken");
		HS.input_waiting = 0; HS.input_ready = 0; memset(HS.input, 0, sizeof HS.input);
		hs_attached = 0;
		hk_remote_idle = rc;
		if (was) { setenv("HAKO_REMOTE_IDLE", was, 1); free(was); } else unsetenv("HAKO_REMOTE_IDLE");
	}
#endif
	char path[] = "/tmp/hako-stream-XXXXXX";
	int fd = mkstemp(path);
	ck(fd >= 0, "stream pipe: a scratch file");
	if (fd < 0) return;
	static char chunk[65536];
	memset(chunk, 'x', sizeof chunk);
	for (int i = 0; i < 16; i++) if (write(fd, chunk, sizeof chunk) < 0) break;   /* far more than a pipe holds */
	close(fd);
	char url[64];
	snprintf(url, sizeof url, "file://%s", path);
	hkHttpReq req;
	memset(&req, 0, sizeof req);
	req.method = "GET";
	req.url = url;
	req.stream = 1;
	void *h = hk_http_open(&req);
	ck(h != NULL, "stream pipe: opens");
	if (!h) { unlink(path); return; }
	char line[256];
	ck(hk_http_gets(h, line, sizeof line) != NULL, "stream pipe: reads");
	pid_t kid = fork();
	if (kid == 0) { execlp("sleep", "sleep", "4", (char *)NULL); _exit(127); }
	time_t t0 = time(NULL);
	hk_http_close(h);
	ck(time(NULL) - t0 < 2, "stream pipe: hanging up does not wait on a process started since");
	kill(kid, SIGKILL);
	waitpid(kid, NULL, 0);
	unlink(path);
}

/* Resume used to send the model the last 40 rows of the log and nothing else: the
   goal and every decision before them were gone, and a model asked about them made
   some up. The opening request and a digest of the rest come back now. */
static void resume_tests(void) {
	char keep[PATH_MAX], tmpl[] = "/tmp/hakoresumeXXXXXX", cmd[PATH_MAX + 16], path[PATH_MAX];
	if (!getcwd(keep, sizeof keep)) keep[0] = '\0';
	char *root = mkdtemp(tmpl);
	ck(root != NULL, "resume: a scratch folder");
	if (!root || chdir(root)) return;
	char *was_id = E.session_id;

	/* a log from before digests were logged: 300 turns after the opening request */
	E.session_id = strdup("resumeold");
	hkLogMessage("user", "the codename is brass heron, build tally");
	for (int i = 0; i < 300; i++) {
		char u[64], a[64];
		snprintf(u, sizeof u, "turn %d", i);
		snprintf(a, sizeof a, "done %d", i);
		hkLogMessage("user", u);
		hkLogMessage("assistant", a);
	}
	aiData a;
	memset(&a, 0, sizeof a);
	clInitAI(&a);
	hkLoadHistoryTail(&a, AI_HISTORY_MAX, 40);
	ck(a.message_count > 2 && strstr(a.messages[0].content, "brass heron"), "resume: the opening request comes back first");
	ck(a.message_count > 2 && !strncmp(a.messages[1].content, HK_CTX_DIGEST_HEAD, strlen(HK_CTX_DIGEST_HEAD)), "resume: then a digest of what the tail leaves out");
	ck(a.message_count > 2 && strstr(a.messages[1].content, "turn "), "resume: the digest says what was asked");
	ck(a.message_count > 2 && strstr(a.messages[a.message_count - 1].content, "done 299"), "resume: the tail is still verbatim");
	ck(a.message_count < 60, "resume: and the whole is small");
	int shown = 0;
	for (int i = 0; i < a.history_count; i++) if (a.history[i] && strstr(a.history[i], HK_CTX_DIGEST_HEAD)) shown++;
	ck(shown == 0, "resume: the digest is for the model, not the transcript");
	clCleanupAI(&a);

	/* a short chat has nothing to add */
	E.session_id = strdup("resumeshort");
	hkLogMessage("user", "just this");
	hkLogMessage("assistant", "ok");
	memset(&a, 0, sizeof a);
	clInitAI(&a);
	hkLoadHistoryTail(&a, AI_HISTORY_MAX, 40);
	ck(a.message_count == 2 && !strcmp(a.messages[0].content, "just this"), "resume: a short chat comes back as it was");
	clCleanupAI(&a);

	/* a fold logs its digest, so what it folded survives a kill */
	E.session_id = strdup("resumefold");
	memset(&a, 0, sizeof a);
	clInitAI(&a);
	hkLogMessage("user", "the goal is a tally tool");
	aiPushMessage(&a, "user", "the goal is a tally tool");
	for (int i = 0; i < 30; i++) {
		char u[80], r[900];
		snprintf(u, sizeof u, "%s %d", i == 3 ? "we rejected hsearch because it is not reentrant, step" : "step", i);
		snprintf(r, sizeof r, "ok %d %0800d", i, 0);
		aiPushMessage(&a, "user", u);
		aiPushMessage(&a, "assistant", r);
	}
	ck(hkCompactHistory(&a, NULL) > 0, "resume: the chat folds");
	clCleanupAI(&a);
	for (int i = 0; i < 60; i++) { hkLogMessage("user", "later"); hkLogMessage("assistant", "fine"); }
	memset(&a, 0, sizeof a);
	clInitAI(&a);
	hkLoadHistoryTail(&a, AI_HISTORY_MAX, 40);
	ck(a.message_count > 2 && strstr(a.messages[1].content, "hsearch"), "resume: what a fold kept survives a kill");
	clCleanupAI(&a);

	/* a chat two hakos shared: the other one's turns are theirs, not this model's */
	char was_name[24];
	snprintf(was_name, sizeof was_name, "%s", hk_agent_name);
	E.session_id = strdup("resumeshared");
	snprintf(hk_agent_name, sizeof hk_agent_name, "claude");
	hkLogMessage("user", "fix the bug in calc.py");
	hkLogMessage("assistant", "on it");
	hkSessionLogPath(path, sizeof path);
	hk_fs_write(path, "{\"ts\":1,\"role\":\"join\",\"by\":\"sho\",\"with\":\"claude\"}\n", 50, 1);
	snprintf(hk_agent_name, sizeof hk_agent_name, "sho");
	hkLogMessage("user", "hey sho");
	hkLogMessage("system", "worked for 2m 3s");
	hkLogMessage("assistant", "Hello! How can I assist you today?");
	hkLogMessageTo("user", "claude, check calc.py again", "claude", 0);
	snprintf(hk_agent_name, sizeof hk_agent_name, "claude");
	hkLogMessage("assistant", "calc.py is fine now");
	snprintf(hk_agent_name, sizeof hk_agent_name, "sho");
	hkLogMessage("assistant", "<tool_call>{\"name\": \"list_dir\"}</tool_call>a later remark\n@claude are you there");
	snprintf(hk_agent_name, sizeof hk_agent_name, "claude");
	memset(&a, 0, sizeof a);
	clInitAI(&a);
	hkLoadHistoryTail(&a, AI_HISTORY_MAX, 40);
	int own_hello = 0, sho_notice = 0, shown_sho = 0;
	for (int i = 0; i < a.message_count; i++) {
		if (!strcmp(a.messages[i].role, "assistant") && strstr(a.messages[i].content, "How can I assist")) own_hello++;
		if (strstr(a.messages[i].content, "worked for 2m")) sho_notice++;
	}
	for (int i = 0; i < a.history_count; i++) if (a.history[i] && !strcmp(a.history[i], "sho: Hello! How can I assist you today?")) shown_sho++;
	ck(a.message_count == 4 && own_hello == 0, "shared chat: the other hako's answers are not this model's turns");
	ck(a.message_count == 4 && !strcmp(a.messages[2].role, "user") && strstr(a.messages[2].content, "sho was asked: hey sho")
	   && strstr(a.messages[2].content, "[from sho] claude, check calc.py again"), "shared chat: what it said reaches this model as notes, with the line it sent");
	ck(sho_notice == 0 && shown_sho == 1, "shared chat: its notices stay out, its answer is shown as its own");
	ck(hk_resume_notes && strstr(hk_resume_notes, "sho: a later remark"), "shared chat: what came after this model's last turn goes with its next");
	ck(hk_resume_notes && !strstr(hk_resume_notes, "<tool_call") && !strstr(hk_resume_notes, "are you there"),
	   "shared chat: the other's tool calls, and what it said to this one, are not in the notes");
	clCleanupAI(&a);
	free(hk_resume_notes); hk_resume_notes = NULL;

	/* 12-07: a resumed chat drew an old Nous sign-in ("the code is on your clipboard"), "hako
	   0.4.6, and 0.4.7 is out" on 0.4.7, and a "came from a remote device" before each phone line */
	E.session_id = strdup("resumelive");
	hkLogMessage("user", "hi");
	hkLogMessage("system", HK_REMOTE_NOTE);
	hkLogMessage("user", "from the phone");
	ck(hkSlashLiveOnly(":login nous") && hkSlashLiveOnly(":update") && hkSlashLiveOnly("/usage")
	   && !hkSlashLiveOnly(":name x") && !hkSlashLiveOnly(":updates") && !hkSlashLiveOnly("update"),
	   "live notes: sign-in, update and usage are for the moment, other commands are not");
	memset(&a, 0, sizeof a);
	clInitAI(&a);
	hk_live_only = 1;
	aiAddHistory(&a, "the code is on your clipboard");
	hk_live_only = 0;
	aiAddHistory(&a, "chat named: x");
	ck(a.history_count >= 2 && !strcmp(a.history[a.history_count - 2], "the code is on your clipboard"),
	   "live notes: still shown here (and so on a remote device) as they happen");
	clCleanupAI(&a);
	hkSessionLogPath(path, sizeof path);
	char *t = hkReadFileAll(path, 1 << 20);
	cknot(t, "on your clipboard", "live notes: a sign-in's steps are not saved with the chat");
	ckstr(t, "chat named: x", "live notes: other notes are, as before");
	ckstr(t, HK_REMOTE_NOTE, "live notes: the log still records which lines came from a remote device");
	free(t);
	memset(&a, 0, sizeof a);
	clInitAI(&a);
	hkLoadHistoryTail(&a, AI_HISTORY_MAX, 40);
	int remote_rows = 0, phone_line = 0;
	for (int i = 0; i < a.history_count; i++) {
		if (a.history[i] && !strcmp(a.history[i], HK_REMOTE_NOTE)) remote_rows++;
		if (a.history[i] && !strcmp(a.history[i], "from the phone")) phone_line++;
	}
	ck(remote_rows == 0 && phone_line == 1, "live notes: a resumed chat shows the phone's line without the record before it");
	clCleanupAI(&a);

	/* a model's line for another hako: where it starts and stops */
	{
		char to[24];
		const char *b, *e, *r1 = "Sure.\n**@sho2:** hi there\nhow are you\n\nbye", *s = hkNextAddressed(r1, to, &b, &e);
		ck(s && !strcmp(to, "sho2") && !strncmp(b, "hi there\nhow are you", (size_t)(e - b)) && e - b == 20,
		   "@name: a line that starts with it, to a blank line, marks and all");
		ck(!hkNextAddressed("@sho's idea was fine", to, &b, &e) && !hkNextAddressed("ask @sho later", to, &b, &e),
		   "@name: a line about a hako, or one naming it midway, is for no one");
		s = hkNextAddressed("@sho one\n@gpt two", to, &b, &e);
		ck(s && !strcmp(to, "sho") && e - b == 3 && hkNextAddressed(e, to, &b, &e) && !strcmp(to, "gpt"), "@name: the next @ line starts the next one");
		char d[] = "ok then\n@claude are you there\nstill\n\n@gpt hi\nthe end";
		hkDropLinesTo(d, "claude");
		ck(!strcmp(d, "ok then\n\n\n@gpt hi\nthe end"), "@name: what was said to one is dropped from what it is shown, the rest kept");
	}

	/* one hako that switched models: every row is still its own */
	E.session_id = strdup("resumeswitch");
	snprintf(hk_agent_name, sizeof hk_agent_name, "gpt");
	hkLogMessage("user", "start here");
	hkLogMessage("assistant", "gpt answered");
	snprintf(hk_agent_name, sizeof hk_agent_name, "claude");
	hkLogMessage("user", "go on");
	memset(&a, 0, sizeof a);
	clInitAI(&a);
	hkLoadHistoryTail(&a, AI_HISTORY_MAX, 40);
	ck(a.message_count == 3 && !strcmp(a.messages[1].role, "assistant") && !strcmp(a.messages[1].content, "gpt answered"),
	   "one hako, two models: its chat comes back as it was");
	clCleanupAI(&a);

	/* :sessions read a file hako stopped writing, and said there was no history (12-26) */
	E.session_id = strdup("resumequote");
	hkLogMessage("user", "say \"h\303\251llo\"\nplease");
	memset(&a, 0, sizeof a);
	clInitAI(&a);
	hkHandleSlash(&a, ":sessions");
	int listed = 0, others = 0;
	for (int i = 0; i < a.history_count; i++) {
		if (a.history[i] && !strncmp(a.history[i], "*resumequote  0m ", 17) && strstr(a.history[i], "say \"h\303\251llo\" please")) listed = 1;
		if (a.history[i] && a.history[i][0] == ' ' && strstr(a.history[i], "resumeswitch  0m ")) others = 1;
	}
	ck(listed && others, ":sessions: every chat of the folder, the open one marked, its first words as they were typed");
	hkHandleSlash(&a, ":history");                   /* the same dead file, named to whoever looked for the chat */
	const char *file = a.history_count ? a.history[a.history_count - 1] : "";
	ck(file && strstr(file, "/sessions/resumequote.jsonl") && access(file, F_OK) == 0, ":history: the chat's own file, and it is there");
	clCleanupAI(&a);

	/* a chat of notices only (a second hako's own, never used) is not listed */
	E.session_id = strdup("onlynotices");
	hkLogMessage("system", "no hako or chat by that name here");
	clSessionInfo si[32];
	int ns = clEnumerateSessions(si, 32), has_notices = 0, has_short = 0;
	for (int i = 0; i < ns; i++) { if (!strcmp(si[i].id, "onlynotices")) has_notices = 1; if (!strcmp(si[i].id, "resumeshort")) has_short = 1; }
	ck(has_short && !has_notices, "chat list: a chat of notices only is left out");
	snprintf(hk_agent_name, sizeof hk_agent_name, "%s", was_name);

	/* two hakos on one log: every row whole, however long */
	E.session_id = strdup("resumetwo");
	hkSessionLogPath(path, sizeof path);
	static char big[120000];
	memset(big, 'x', sizeof big - 1);
	pid_t kids[2];
	for (int k = 0; k < 2; k++) {
		kids[k] = fork();
		if (kids[k] == 0) { for (int i = 0; i < 60; i++) hkLogMessage("user", big); _exit(0); }
	}
	for (int k = 0; k < 2; k++) waitpid(kids[k], NULL, 0);
	char *log = hk_fs_read(path, 64 * 1024 * 1024, NULL);
	int rows = 0, whole = 0;
	for (char *l = log; l && *l; ) {
		char *nl = strchr(l, '\n');
		if (!nl) break;
		rows++;
		if (nl - l > 100000 && !strncmp(l, "{\"ts\":", 6) && !strncmp(nl - 2, "\"}", 2) && !memchr(l + 6, '{', (size_t)(nl - l - 6))) whole++;
		l = nl + 1;
	}
	free(log);
	ck(rows == 120 && whole == 120, "two hakos on one log: every row whole");

	E.session_id = was_id;
	if (keep[0] && chdir(keep)) {}
	snprintf(cmd, sizeof cmd, "rm -rf %s", root);
	if (system(cmd)) {}
}

static void long_session_tests(void) {
	char blob[2049], m[2300];
	memset(blob, 'x', sizeof(blob) - 1);
	blob[sizeof(blob) - 1] = '\0';

	/* one prompt, then nothing but native tool calls: no plain user message in the tail */
	aiData a;
	memset(&a, 0, sizeof(a));
	pthread_mutex_init(&a.lock, NULL);
	a.system_prompt = strdup("sys");
	aiPushMessage(&a, "user", "the goal: fix the parser");
	for (int i = 0; i < 40; i++) {
		snprintf(m, sizeof(m), "[{\"type\":\"tool_use\",\"id\":\"t%d\",\"name\":\"read_file\",\"input\":{}}]", i);
		aiPushMessageRaw(&a, "assistant", m, 1);
		snprintf(m, sizeof(m), "[{\"type\":\"tool_result\",\"tool_use_id\":\"t%d\",\"content\":\"%s\"}]", i, blob);
		aiPushMessageRaw(&a, "user", m, 1);
	}
	long before = hkContextUsed(&a);
	ck(hkCompactHistory(&a, NULL) > 0, "a long native tool turn folds without waiting for the next prompt");
	ck(hkContextUsed(&a) < before / 2, "and that cuts the tokens");
	ckstr(a.messages[0].content, "the goal", "and keeps the goal");
	ckstr(a.messages[1].content, "ran read_file", "its digest names the tool, not the JSON");
	ck(a.messages[1].content && !strstr(a.messages[1].content, "tool_use_id"), "its digest has no raw tool JSON");
	ck(a.messages[2].raw && !strcmp(a.messages[2].role, "assistant") && strstr(a.messages[2].content, "tool_use"),
	   "the tail opens on a tool call, so no tool result is orphaned");
	/* Claude's thoughts are good only behind what they were had behind (12-26) */
	for (int i = 2; i < a.message_count; i += 2) {
		snprintf(m, sizeof(m), "[{\"type\":\"thinking\",\"thinking\":\"a ] } \\\"type\\\"\",\"signature\":\"FAKE%d\"},{\"type\":\"redacted_thinking\",\"data\":\"FAKE\"},"
		         "{\"type\":\"tool_use\",\"id\":\"t%d\",\"name\":\"grep\",\"input\":{\"pattern\":\"thinking\"}}]", i, i);
		free(a.messages[i].content); a.messages[i].content = strdup(m);
	}
	ck(a.message_count == 8 && hkDropThoughts(&a, 4) == 4 && strstr(a.messages[2].content, "FAKE2") && !strstr(a.messages[4].content, "FAKE") && !strstr(a.messages[6].content, "FAKE"),
	   "thoughts: those from the change on go, the hidden ones too, an earlier one stays");
	ck(!strcmp(a.messages[4].content, "[{\"type\":\"tool_use\",\"id\":\"t4\",\"name\":\"grep\",\"input\":{\"pattern\":\"thinking\"}}]"), "thoughts: the call beside one is left as it was");
	for (int i = 0; i < 20; i++) {
		aiPushMessageRaw(&a, "assistant", a.messages[2].content, 1);
		aiPushMessageRaw(&a, "user", a.messages[3].content, 1);
	}
	int stale = 0;
	ck(hkCompactHistory(&a, NULL) > 0 && a.message_count == 8, "a chat with thoughts folds");
	for (int i = 0; i < a.message_count; i++) stale += strstr(a.messages[i].content, "\"thinking\"") != NULL && strstr(a.messages[i].content, "signature") != NULL;
	ck(!stale, "and none is left in what the fold keeps: what stood before them is gone");
	long_msg_free(&a);

	/* the same with the OpenAI shape: one call, then its "tool" answer */
	aiData o;
	memset(&o, 0, sizeof(o));
	pthread_mutex_init(&o.lock, NULL);
	o.system_prompt = strdup("sys");
	aiPushMessage(&o, "user", "the goal: fix the parser");
	for (int i = 0; i < 40; i++) {
		snprintf(m, sizeof(m), "\"tool_calls\":[{\"id\":\"c%d\",\"function\":{\"name\":\"grep\",\"arguments\":\"{}\"}}]", i);
		aiPushMessageRaw(&o, "assistant", m, 2);
		snprintf(m, sizeof(m), "\"tool_call_id\":\"c%d\",\"content\":\"%s\"", i, blob);
		aiPushMessageRaw(&o, "tool", m, 2);
	}
	ck(hkCompactHistory(&o, NULL) > 0, "the OpenAI tool shape folds too");
	ckstr(o.messages[1].content, "ran grep", "its digest names the tool");
	ck(!strcmp(o.messages[2].role, "assistant"), "its tail opens on the call, never on a tool answer");
	long_msg_free(&o);

	/* folds of folds: what the person said survives every one, and the digest stays small */
	long window_was = E.ai_context_window;
	E.ai_context_window = 8192;
	aiData f;
	memset(&f, 0, sizeof(f));
	pthread_mutex_init(&f.lock, NULL);
	f.system_prompt = strdup("sys");
	aiPushMessage(&f, "user", "the goal: ship it");
	aiPushMessage(&f, "assistant", "ok");
	aiPushMessage(&f, "user", "always use port 8443 for the proxy");
	int total = 0;
	for (int round = 0; round < 12; round++) {
		for (int i = 0; i < 14; i++) {
			aiPushMessage(&f, "assistant", blob);
			snprintf(m, sizeof(m), "<observation tool=\"read_file\">%s</observation>", blob);
			aiPushMessage(&f, "user", m);
		}
		snprintf(m, sizeof(m), "round %d request", round);
		aiPushMessage(&f, "user", m);
		aiPushMessage(&f, "assistant", "ok");
		for (int i = 0; i < 6; i++) aiPushMessage(&f, i % 2 ? "assistant" : "user", "tail");
		int n = hkCompactHistory(&f, NULL);
		ck(n > 0, "each round folds");
		total += n;
		ckstr(f.messages[1].content, "port 8443", "a rule from the first turn survives another fold");
		ckstr(f.messages[0].content, "the goal", "the goal survives another fold");
		ck(strlen(f.messages[1].content) < 6000, "the digest stays small");
		ck(!strncmp(f.messages[1].content, "[earlier conversation compacted", 31), "a folded digest is still one digest");
	}
	ckstr(f.messages[1].content, "round 11 request", "the newest folded request is in the digest, not cut as the oldest would keep");
	char want[80];
	snprintf(want, sizeof(want), "compacted \xE2\x80\x94 %d messages", total);
	ckstr(f.messages[1].content, want, "the digest counts every message ever folded");
	long_msg_free(&f);
	E.ai_context_window = window_was;

	/* the words providers use for a conversation that no longer fits, and not a rate limit */
	ck(hkIsContextOverflow("{\"message\":\"prompt is too long: 210000 tokens > 200000 maximum\"}"), "overflow: Anthropic's words");
	ck(hkIsContextOverflow("{\"code\":\"context_length_exceeded\"}"), "overflow: OpenAI's code");
	ck(hkIsContextOverflow("exceeds the maximum number of tokens allowed"), "overflow: Gemini's words");
	ck(!hkIsContextOverflow("{\"message\":\"rate limit: too many tokens per minute\"}"), "overflow: a rate limit is not one");
	ck(!hkIsContextOverflow(NULL), "overflow: no answer is not one");

	/* a local engine out of room drops half: never the goal */
	aiData g;
	memset(&g, 0, sizeof(g));
	pthread_mutex_init(&g.lock, NULL);
	g.system_prompt = strdup("sys");
	aiPushMessage(&g, "user", "the goal: stay");
	for (int i = 0; i < 9; i++) aiPushMessage(&g, i % 2 ? "user" : "assistant", "filler");
	ck(hkMithraeumTrimOldest(&g) > 0, "the engine's retry drops messages");
	ckstr(g.messages[0].content, "the goal", "and keeps the goal");
	long_msg_free(&g);
}

/* 12-04, the phone: a system prompt half of a small window, and every turn refolded
   (a fold left the chat a few points under the line, the next turn crossed it). A fold
   rewrites the chat's start, which a local engine reads again: 70-90 s a turn. */
/* 12-04 (the user): a reply drawn later (a reload, the list) wore the provider on now,
   not the one that wrote it. Each reply says its own, in its event and its log row. */
static void reply_tag_tests(void) {
	int pt = E.ai_provider_type; char *pm = E.ai_model;
	E.ai_provider_type = AI_PROVIDER_MITHRAEUM; E.ai_model = "hako-sho";
	char t[160];
	hkReplyTag(t, sizeof t);
	ck(strstr(t, "\"provider\":\"mithraeum\"") && strstr(t, "\"model\":\"hako-sho\""), "reply tag: the provider and model that wrote it");
	E.ai_model = "evil\"model\\x";
	hkReplyTag(t, sizeof t);
	ck(strstr(t, "\"model\":\"evilmodelx\"") != NULL, "reply tag: nothing that would need escaping gets in");
	E.ai_provider_type = pt; E.ai_model = pm;
}

/* --- a whole-file write lands whole: a full disk leaves the old file, not half a new one --- */
static void replace_tests(void) {
#ifndef _WIN32
	char tmpl[] = "/tmp/hakorepXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { ck(0, "replace: mkdtemp"); return; }
	char f[PATH_MAX], via[PATH_MAX], cmd[PATH_MAX + 16];
	snprintf(f, sizeof f, "%s/keep.c", dir);
	ck(hk_fs_write(f, "int old;\n", 9, 0) == 0, "replace: first write");
	/* a file size cap stands in for a full disk: write() stops part way */
	size_t big = 256 * 1024;
	char *body = malloc(big);
	if (body) memset(body, 'x', big);
	struct rlimit was, cap;
	getrlimit(RLIMIT_FSIZE, &was);
	cap = was;
	cap.rlim_cur = 64 * 1024;
	void (*old)(int) = signal(SIGXFSZ, SIG_IGN);
	setrlimit(RLIMIT_FSIZE, &cap);
	int r = body ? hk_fs_write(f, body, big, 0) : -1;
	char lg[PATH_MAX];
	snprintf(lg, sizeof lg, "%s/log.jsonl", dir);
	hk_fs_write(lg, "a\n", 2, 1);
	int ra = body ? hk_fs_write(lg, body, big, 1) : -1;
	setrlimit(RLIMIT_FSIZE, &was);
	signal(SIGXFSZ, old);
	ck(r != 0, "replace: a write that cannot land says so");
	long n = 0;
	char *got = hk_fs_read(f, 0, &n);
	ck(got && n == 9 && !memcmp(got, "int old;\n", 9), "replace: a failed write leaves the old file whole");
	free(got);
	ck(ra != 0, "replace: an append that cannot land says so");
	hk_fs_write(lg, "b\n", 2, 1);
	got = hk_fs_read(lg, 0, &n);
	ck(got && n == 4 && !memcmp(got, "a\nb\n", 4), "replace: a cut append leaves no half row for the next");
	free(got);
	unlink(lg);
	int entries = 0;
	DIR *d = opendir(dir);
	for (struct dirent *e; d && (e = readdir(d)) != NULL; )
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) entries++;
	if (d) closedir(d);
	ck(entries == 1, "replace: no temp file left behind");
	struct stat st;
	chmod(f, 0755);
	ck(hk_fs_write(f, "#!/bin/sh\n", 10, 0) == 0 && stat(f, &st) == 0 && (st.st_mode & 0777) == 0755,
	   "replace: the file keeps its mode");
	snprintf(via, sizeof via, "%s/via", dir);
	ck(symlink(f, via) == 0, "replace: symlink");
	ck(hk_fs_write(via, "new\n", 4, 0) == 0, "replace: write through a symlink");
	ck(lstat(via, &st) == 0 && S_ISLNK(st.st_mode), "replace: a symlink stays a symlink");
	got = hk_fs_read(f, 0, &n);
	ck(got && n == 4 && !memcmp(got, "new\n", 4), "replace: the link's target gets the bytes");
	free(got);
	free(body);
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
	if (system(cmd)) {}
#endif
}

#ifndef _WIN32
/* s copied so its terminator is the last byte before an unmapped page: a parser
   that reads past the end faults here, where without ASan it would read on quietly */
static const char *guarded(const char *s) {
	static char *map;
	static size_t pg;
	if (!map) {
		pg = (size_t)sysconf(_SC_PAGESIZE);
		char *m = mmap(NULL, pg * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
		if (m == MAP_FAILED || mprotect(m + pg, pg, PROT_NONE) != 0) return s;
		map = m;
	}
	size_t n = strlen(s) + 1;
	if (n > pg) return s;
	return memcpy(map + pg - n, s, n);
}
#else
static const char *guarded(const char *s) { return s; }
#endif

/* --- inputs the fuzzer found (tools/fuzz.c), each at the very end of its buffer --- */
static void fuzz_found_tests(void) {
	/* 12-05: another hako's reply ending in "- " or "#" (a shared chat reloading) went
	   past the end of the text and wrote past the end of its copy */
	char *r = hkPlainShown(guarded("done:\n- "));
	ck(r && !strcmp(r, "done:\n\xC2\xB7 "), "plain shown: a bullet with nothing after it");
	free(r);
	r = hkPlainShown(guarded("a\n#"));
	ck(r && !strcmp(r, "a\n"), "plain shown: a heading mark closing the text");
	free(r);
	r = hkPlainShown(guarded("## "));
	ck(r && !*r, "plain shown: only a heading mark");
	free(r);
}

/* --- what the sanitizers found (make test-san: ASan + UBSan, no recovery) --- */
static void sanitizer_found_tests(void) {
	/* 12-05: the command menu's repaint signature overflowed a signed long on a word of
	   eight letters (undefined behavior); only the UBSan build shows it */
	int was_live = cl_menu_live, was_hidden = cl_menu_hidden;
	cl_menu_live = 1; cl_menu_hidden = 0;
	long a = clMenuCompute(":sessions", 9), b = clMenuCompute(":sessions", 9);
	ck(a > 0 && a == b, "menu signature: a long word, positive and the same twice");
	cl_menu_live = was_live; cl_menu_hidden = was_hidden;
	cl_menu_n = 0;
}

/* 12-05: a chat's id was the clock's second and rand() seeded from the clock and the
   pid, so two chats begun in one second had one id wherever the pid never changes (the
   browser build: always the same): studio's new chat came back as the open one */
static void session_id_tests(void) {
	char *was = E.session_id ? strdup(E.session_id) : NULL;
	hkGenSessionId();
	char a[17]; snprintf(a, sizeof a, "%s", E.session_id);
	hkGenSessionId();
	ck(strlen(a) >= 9 && strcmp(a, E.session_id) != 0, "session id: two begun in one second differ");
	ck(strspn(E.session_id, "0123456789abcdef") == strlen(E.session_id), "session id: hex only");
	free(E.session_id); E.session_id = was;
}

/* 12-07: a resumed chat showed "chat color: u001b[38;2;150;110;190mpurple": the session log
   keeps control bytes as \u escapes and the loader dropped the backslash. The same decoder
   reads tool arguments, so a model's café reached a file as "cafu00e9" */
/* --- your lines' band: its shade from what the terminal says of its colors (12-13) --- */
static void band_tests(void) {
	unsigned v = 0;
	ck(clParseOscRgb("\x1b]11;rgb:1e1e/1e1e/1e1e\x1b\\", &v) && v == 0x1e1e1e, "band: a four-digit answer");
	ck(clParseOscRgb("rgb:f/8/0", &v) && v == 0xff8800, "band: a one-digit answer scales to a byte");
	ck(clParseOscRgb("rgb:ffff/0000/8080", &v) && v == 0xff0080, "band: each part on its own");
	ck(!clParseOscRgb("rgb:12/34", &v) && !clParseOscRgb("rgb:zz/00/00", &v) && !clParseOscRgb(NULL, &v), "band: a broken answer is no color");
	int tc = cl_truecolor; cl_truecolor = 1;
	hk_term_bg = hk_term_fg = HK_NO_RGB;
	clTermColorsFrom("\x1b]10;rgb:d4d4/d4d4/d4d4\x1b\\\x1b]11;rgb:1e1e/1e1e/1e1e\x07\x1b[?62;22c");
	ck(hk_term_bg == 0x1e1e1e && hk_term_fg == 0xd4d4d4, "band: ink and ground read from one reply");
	clBandFrom(hk_term_bg, hk_term_fg);
	ck(!strcmp(cl_band, "\x1b[48;2;53;53;53m"), "band: a little of the ink over a dark ground");
	clBandFrom(0x1e1e1e, HK_NO_RGB);
	ck(!strcmp(cl_band, "\x1b[48;2;59;59;59m"), "band: no ink said, white over a dark ground");
	hkTermBgSet("light");
	ck(!strcmp(cl_band, "\x1b[48;2;230;230;230m") && hk_term_bg_rc, "band: term_bg=light, a shade darker, and no asking");
	hkTermBgSet("#102030");
	ck(hk_term_bg == 0x102030 && cl_band[0], "band: term_bg=#rrggbb");
	hkTermBgSet("off");
	ck(!cl_band[0] && hk_term_bg_rc, "band: term_bg=off, none");
	clBandFrom(HK_NO_RGB, HK_NO_RGB);
	ck(!cl_band[0], "band: a ground not known, no band");
	cl_truecolor = 0; clBandFrom(0x1e1e1e, 0xd4d4d4);
	ck(!strncmp(cl_band, "\x1b[48;5;", 7), "band: 256 colors where truecolor is not");
	hkTermBgSet("auto");
	ck(!hk_term_bg_rc, "band: term_bg=auto asks again");
	cl_truecolor = tc; cl_band[0] = '\0'; hk_term_bg = hk_term_fg = HK_NO_RGB;
}

static void json_unicode_tests(void) {
	struct { const char *in, *want, *what; } t[] = {
		{ "a\\u001b[0mb",    "a\x1b[0mb",          "json \\u: a control byte comes back" },
		{ "caf\\u00e9",      "caf\xC3\xA9",        "json \\u: a two-byte character" },
		{ "\\u2014",         "\xE2\x80\x94",       "json \\u: a three-byte character" },
		{ "\\ud83d\\ude00",  "\xF0\x9F\x98\x80",   "json \\u: a surrogate pair is one character" },
		{ "x\\ud83dy",       "x\xEF\xBF\xBDy",     "json \\u: a lone surrogate is a replacement mark" },
		{ "\\u0000",         "\\u0000",            "json \\u: NUL stays as written" },
		{ "\\u12",           "\\u12",              "json \\u: a short escape stays as written" },
		{ "\\uZZZZ",         "\\uZZZZ",            "json \\u: a broken escape stays as written" },
		{ "\\\\u00e9",       "\\u00e9",            "json \\u: an escaped backslash is not an escape" },
		{ "\\b\\f",          "\b\f",               "json: backspace and form feed" },
	};
	for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
		char *u = hkJsonUnescape(t[i].in, (int)strlen(t[i].in));
		ck(u && !strcmp(u, t[i].want), t[i].what);
		free(u);
	}
	const char *note = "chat color: \x1b[38;2;150;110;190mpurple\x1b[0m";
	char esc[256]; hkJsonEscapeInto(note, esc, sizeof esc);
	char *back = hkJsonUnescape(esc, (int)strlen(esc));
	ck(back && !strcmp(back, note), "json: a colored note survives the session log and resume");
	free(back);
	/* the same note live, to a page or the Rei pane: a raw ESC made the event invalid JSON */
	char pe[256];
	clPipeEscape(note, pe, sizeof pe);
	ck(!strcmp(pe, "chat color: purple"), "pipe: a note goes without its color codes");
	clPipeEscape("a\x01" "b\x1b" "c", pe, sizeof pe);
	ck(!strcmp(pe, "a\\u0001b\\u001bc"), "pipe: any other control byte is a JSON escape, never raw");
	clPipeEscape("x\x1b[31", pe, sizeof pe);
	ck(!strcmp(pe, "x\\u001b[31"), "pipe: an unfinished color code is escaped, not dropped");
	char small[8];
	clPipeEscape("\x01\x02", small, sizeof small);
	ck(!strcmp(small, "\\u0001"), "pipe: an escape that does not fit is left out whole");
	char *v = aiExtractStringValue("caf\\u00e9 \\\"ok\\\"\",\"next\":1");
	ck(v && !strcmp(v, "caf\xC3\xA9 \"ok\""), "json: a provider string decodes \\u and stops at its quote");
	free(v);
}

/* 12-05: signing in to Anthropic from an iPad, a code from an older sign-in link was sent
   with the newest attempt's PKCE verifier and refused ("Code challenge failed"); the link's
   state is its own verifier, so the pasted code's #state is the one to send */
static void oauth_verifier_tests(void) {
	const char *now = "NOWNOWNOWNOWNOWNOWNOWNOWNOWNOWNOWNOWNOWNOW1";       /* 43, this attempt's */
	const char *old = "OLD-old_OLD.old~OLDoldOLDoldOLDoldOLDoldOLD2";      /* 44, an earlier link's */
	ck(hkOAuthVerifierFor(old, now) == old, "oauth: a code from an older link goes with that link's verifier");
	ck(hkOAuthVerifierFor(now, now) == now, "oauth: this attempt's code with this attempt's");
	ck(hkOAuthVerifierFor("abc", now) == now, "oauth: a state too short for a verifier leaves this attempt's");
	ck(hkOAuthVerifierFor("abc/def+ghi=abc/def+ghi=abc/def+ghi=abc/def+", now) == now, "oauth: a state with characters no verifier has leaves this attempt's");
	ck(hkOAuthVerifierFor(NULL, now) == now, "oauth: no state, this attempt's");
}

/* 12-05: on a Claude sign-in Anthropic refused Opus 5.5 to hako ("Claude Code 1.0.40 does
   not support this model"), shown raw, and the model stayed on every list. A sign-in's
   refusal is said plainly, with the way out, and the model leaves that sign-in's lists
   for a few days; an API key keeps it, as do older notes */
static void model_limit_tests(void) {
	char tmpl[] = "/tmp/hakolimXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL limits mkdtemp\n"); fails++; return; }
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	setenv("HOME", dir, 1);
	char *was_p = E.ai_oauth_provider, *was_m = E.ai_model;
	E.ai_oauth_provider = "anthropic"; E.ai_model = "claude-opus-5-5";
	aiData d;
	memset(&d, 0, sizeof(d));
	pthread_mutex_init(&d.lock, NULL);
	static char *hl[AI_HISTORY_MAX]; static unsigned char hr[AI_HISTORY_MAX];
	d.history = hl; d.history_role = hr;
	hkReportEmpty(&d, "{\"type\":\"error\",\"error\":{\"type\":\"invalid_request_error\",\"message\":\"Claude Code 1.0.40 does not support this model; version 2.1.280 or newer is required.\"}}", "reply");
	ck(strstr(hk_last_error, "not open to a Claude sign-in") && strstr(hk_last_error, ":login anthropic-api"),
	   "model limits: a sign-in's refusal is said plainly, with the API key way out");
	ck(hkModelLimited("claude-opus-5-5") && !hkModelLimited("claude-opus-5"), "model limits: that model is noted for that sign-in, no other");
	/* esc before a reply's first word blamed the network and the credential (12-26) */
	E.interrupt = 1;
	hkReportEmpty(&d, NULL, "response");
	ck(!strcmp(hk_last_error, "(interrupted)"), "a reply you stopped before its first word is no error");
	E.interrupt = 0;
	char list[3][96] = { "claude-opus-5-5", "claude-opus-5", "claude-sonnet-5-5" };
	ck(hkModelsDropLimited(list, 3) == 2 && !strcmp(list[0], "claude-opus-5") && !strcmp(list[1], "claude-sonnet-5-5"),
	   "model limits: the lists leave it out");
	E.ai_oauth_provider = NULL;
	ck(!hkModelLimited("claude-opus-5-5"), "model limits: an API key keeps every model");
	E.ai_oauth_provider = "anthropic";
	char path[640];
	hkModelLimitPath(path, sizeof path);
	char old[200];
	snprintf(old, sizeof old, "anthropic\tclaude-opus-5-5\t%ld\n", hk_time_unix() - 4 * 86400L);
	hk_fs_write(path, old, strlen(old), 0);
	ck(!hkModelLimited("claude-opus-5-5"), "model limits: a note days old is let go, so hako asks again");
	E.ai_oauth_provider = was_p; E.ai_model = was_m;
	for (int i = 0; i < d.history_count; i++) free(d.history[i]);
	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
}

/* 12-06, a real task with Opus on a Claude sign-in from the phone: the turn stopped at 25
   tool rounds three times; a file was "too large for one write" at 8192 tokens out; the
   5 hour window went from 71% to "would exceed your account's rate limit" unannounced,
   and that said only "try again later" */
static void usage_tests(void) {
	int was_t = E.ai_provider_type, was_s = E.ai_stream;
	char *was_p = E.ai_oauth_provider, *was_ep = E.ai_endpoint;
	E.ai_endpoint = NULL;                    /* Groq's or a router's would ask for less */
	unsetenv("HAKO_MAX_ITERS");
	E.ai_provider_type = AI_PROVIDER_MITHRAEUM; ck(hkToolRoundCap() == 25, "tool cap: a local model keeps 25 rounds");
	E.ai_provider_type = AI_PROVIDER_OLLAMA;    ck(hkToolRoundCap() == 25, "tool cap: ollama keeps 25");
	E.ai_provider_type = AI_PROVIDER_ANTHROPIC; ck(hkToolRoundCap() == 100, "tool cap: a cloud model gets 100");
	setenv("HAKO_MAX_ITERS", "300", 1); ck(hkToolRoundCap() == 300, "tool cap: HAKO_MAX_ITERS up to 500");
	setenv("HAKO_MAX_ITERS", "0", 1);   ck(hkToolRoundCap() == 100, "tool cap: a bad HAKO_MAX_ITERS leaves the default");
	unsetenv("HAKO_MAX_ITERS");
	E.ai_oauth_provider = "anthropic";
	ck(hkOutputCap(AI_PROVIDER_ANTHROPIC, "claude-opus-5") == 32000, "output: Opus streamed on a sign-in, 32000");
	E.ai_oauth_provider = NULL; E.ai_stream = 0;
	ck(hkOutputCap(AI_PROVIDER_ANTHROPIC, "claude-sonnet-5-5") == 16000, "output: Claude whole (no stream), 16000");
	ck(hkOutputCap(AI_PROVIDER_ANTHROPIC, "claude-3-5-sonnet-latest") == 4096, "output: an old Claude keeps the old size");
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "gpt-5.5") == 32000, "output: GPT-5, 32000");
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "llama-3.3-70b-versatile") == 4096, "output: another host's model keeps 4096");
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "gpt-6.1-sol") == 32000, "output: GPT-6, 32000 (it had 4096, thinking included)");
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "openai/gpt-6.2-sol") == 32000, "output: GPT-6 through a router, 32000");
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "anthropic/claude-opus-5.5") == 16000, "output: Claude through Nous or OpenRouter, whole, 16000");
	E.ai_stream = 1;
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "anthropic/claude-opus-5.5") == 32000, "output: and streamed, 32000");
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "anthropic/claude-3.5-sonnet") == 4096, "output: an old Claude through a router keeps 4096");
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "openai/gpt-oss-120b") == 4096, "output: gpt-oss keeps 4096");
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "gpt-4.1") == 4096, "output: GPT-4 keeps 4096");
	E.ai_provider_type = was_t; E.ai_stream = was_s; E.ai_oauth_provider = was_p; E.ai_endpoint = was_ep;

	aiData d;
	memset(&d, 0, sizeof(d));
	pthread_mutex_init(&d.lock, NULL);
	static char *hl[AI_HISTORY_MAX]; static unsigned char hr[AI_HISTORY_MAX];
	d.history = hl; d.history_role = hr;
	int was_n = hk_lim_n;
	hkLim was0 = hk_lim[0];
	long now = hk_time_unix();
	hk_lim_n = 1; snprintf(hk_lim[0].name, sizeof hk_lim[0].name, "5h"); hk_lim[0].pct = 85; hk_lim[0].reset = now + 7200;
	hk_lim_warned_reset = -1; hk_lim_warned_at = 0;
	hkLimitsWarn(&d);
	ck(d.history_count == 1 && strstr(d.history[0], "5h 85% used, resets in"), "limits: 80 percent is said, with when it resets");
	hkLimitsWarn(&d);
	ck(d.history_count == 1, "limits: and once");
	hk_lim[0].pct = 92; hkLimitsWarn(&d);
	ck(d.history_count == 2 && strstr(d.history[1], "92% used"), "limits: 90 percent is said again");
	hk_lim[0].pct = 85; hk_lim[0].reset = now + 7200 + 5 * 3600; hkLimitsWarn(&d);
	ck(d.history_count == 3, "limits: a window started over warns anew");
	hk_lim[0].pct = 100; hk_lim[0].reset = now + 7200 + 30;       /* 30: a second passing on the way made it 1h59m */
	hkReportEmpty(&d, "{\"type\":\"error\",\"error\":{\"type\":\"rate_limit_error\",\"message\":\"This request would exceed your account's rate limit. Please try again later.\"}}", "reply");
	ck(strstr(hk_last_error, "rate limit") && strstr(hk_last_error, "resets in 2h"), "limits: a rate limit says when it lifts");
	hk_lim_n = was_n; hk_lim[0] = was0;
	for (int i = 0; i < d.history_count; i++) free(d.history[i]);
}

static void refold_tests(void) {
	long was = E.ai_context_window;
	E.ai_context_window = 2000;                       /* tokens */
	aiData h;
	memset(&h, 0, sizeof(h));
	pthread_mutex_init(&h.lock, NULL);
	static char *hl[AI_HISTORY_MAX]; static unsigned char hr[AI_HISTORY_MAX];
	h.history = hl; h.history_role = hr;              /* a fold says so in the chat */
	char *sys = malloc(4001);
	memset(sys, 's', 4000); sys[4000] = '\0';         /* 1000 tokens: half the window, as on the phone */
	h.system_prompt = sys;
	char big[401], small[41];
	memset(big, 'b', 400); big[400] = '\0';           /* a tool's output: what a fold is for */
	memset(small, 'a', 40); small[40] = '\0';         /* a short exchange: 28 tokens, under 2 points */
	aiPushMessage(&h, "user", "the goal");
	for (int i = 0; i < 3; i++) { aiPushMessage(&h, "user", small); aiPushMessage(&h, "assistant", big); }
	while (hkContextPercent(&h) < HK_CTX_TRIGGER) { aiPushMessage(&h, "user", small); aiPushMessage(&h, "assistant", small); }
	ck(hkShouldFold(&h), "refold: at the line, it folds");
	int first = hkAutoFold(&h), after = hkContextPercent(&h);
	ck(first > 0 && after < HK_CTX_TRIGGER, "refold: the first fold goes under the line");
	while (hkContextPercent(&h) < HK_CTX_TRIGGER || h.message_count <= h.compact_floor) {
		aiPushMessage(&h, "user", small); aiPushMessage(&h, "assistant", small);
	}
	ck(hkContextPercent(&h) < after + HK_CTX_REFOLD && hkAutoFold(&h) == 0,
	   "refold: past the line again a few short turns later, it does not fold yet");
	for (int i = 0; i < 4; i++) { aiPushMessage(&h, "user", small); aiPushMessage(&h, "assistant", big); }
	ck(hkContextPercent(&h) >= after + HK_CTX_REFOLD && hkAutoFold(&h) > 0, "refold: once the chat has grown enough since, it folds again");
	aiFreeMessages(&h);
	ck(h.compact_pct == 0 && h.compact_floor == 0, "refold: a new chat starts with no fold behind it");
	for (int i = 0; i < h.history_count; i++) free(hl[i]);
	free(h.system_prompt);
	E.ai_context_window = was;
}

/* --- context accounting and compaction --- */
static void compact_tests(void) {
	aiData d;
	memset(&d, 0, sizeof(d));
	pthread_mutex_init(&d.lock, NULL);
	d.system_prompt = strdup("system prompt here");

	ck(hkEstimateTokens("abcd") == 1, "token estimate is bytes/4");
	ck(hkContextWindow() > 0, "every provider reports a window");

	/* too short to be worth folding */
	aiPushMessage(&d, "user", "hello");
	aiPushMessage(&d, "assistant", "hi");
	ck(hkCompactHistory(&d, NULL) == 0, "a short conversation is left alone");

	/* a long one, with tool observations in the middle */
	for (int i = 0; i < 20; i++) {
		char m[64];
		snprintf(m, sizeof(m), "question number %d\nsecond line", i);
		aiPushMessage(&d, "user", m);
		aiPushMessage(&d, "assistant", "<observation tool=\"grep\">lots of output</observation>");
	}
	int before_count = d.message_count;
	int folded = hkCompactHistory(&d, NULL);
	ck(folded > 0, "a long conversation compacts");
	ck(d.message_count < before_count, "compaction removes messages");
	ck(d.message_count >= HK_CTX_KEEP_TAIL, "the recent tail survives");

	/* the opening request must still be there: it states the goal */
	ckstr(d.messages[0].content, "hello", "the first message is preserved");
	ckstr(d.messages[1].content, "compacted", "a digest replaces the middle");
	ckstr(d.messages[1].content, "ran grep", "the digest names tools that ran");
	ck(!strcmp(d.messages[1].role, "user"), "the digest is a user message");

	/* the tail must start on a plain user message, or a tool_result can be
	   orphaned from its tool_use and Anthropic rejects every later turn */
	ck(!strcmp(d.messages[2].role, "user"), "the tail begins on a user message");

	/* compacting again when there is nothing left to fold must be a no-op */
	int again = hkCompactHistory(&d, NULL);
	ck(again == 0 || d.message_count >= HK_CTX_KEEP_TAIL, "repeat compaction is safe");

	/* the real case: big tool output in the middle. This is what compaction is
	   for, and it has to actually reduce the token count. */
	aiData big;
	memset(&big, 0, sizeof(big));
	pthread_mutex_init(&big.lock, NULL);
	big.system_prompt = strdup("sys");
	char blob[4096];
	memset(blob, 'x', sizeof(blob) - 1);
	blob[sizeof(blob) - 1] = '\0';
	aiPushMessage(&big, "user", "find the bug in the parser");
	for (int i = 0; i < 12; i++) {
		aiPushMessage(&big, "assistant", "let me look");
		char obs[4200];
		snprintf(obs, sizeof(obs), "<observation tool=\"read_file\">%s</observation>", blob);
		aiPushMessage(&big, "user", obs);
	}
	long tok_before = hkContextUsed(&big);
	int  big_folded = hkCompactHistory(&big, NULL);
	long tok_after  = hkContextUsed(&big);
	ck(big_folded > 0, "a conversation full of tool output compacts");
	ck(tok_after < tok_before / 2, "compaction cuts the token count substantially");
	ckstr(big.messages[0].content, "find the bug", "the original task survives compaction");
	printf("  (compaction: %ld -> %ld tokens, %d messages folded)\n",
	       tok_before, tok_after, big_folded);
	for (int i = 0; i < big.message_count; i++) { free(big.messages[i].role); free(big.messages[i].content); }
	free(big.messages); free(big.system_prompt);
	pthread_mutex_destroy(&big.lock);

	/* a digest bigger than what it replaces is not a compaction */
	aiData t;
	memset(&t, 0, sizeof(t));
	pthread_mutex_init(&t.lock, NULL);
	for (int i = 0; i < 12; i++) aiPushMessage(&t, i % 2 ? "assistant" : "user", "ok");
	int tiny = hkCompactHistory(&t, NULL);
	ck(tiny == 0, "tiny messages are not replaced by a larger digest");
	for (int i = 0; i < t.message_count; i++) { free(t.messages[i].role); free(t.messages[i].content); }
	free(t.messages);
	pthread_mutex_destroy(&t.lock);

	for (int i = 0; i < d.message_count; i++) { free(d.messages[i].role); free(d.messages[i].content); }
	free(d.messages); free(d.system_prompt);
	pthread_mutex_destroy(&d.lock);
}

/* --- skills: descriptions in the prompt, bodies on demand --- */
static void skill_tests(void) {
	char tmpl[] = "/tmp/hakoskillXXXXXX";
	char *home = mkdtemp(tmpl);
	if (!home) { printf("FAIL skill mkdtemp\n"); fails++; return; }
	char cmd[1024];
	snprintf(cmd, sizeof(cmd), "mkdir -p %s/.hako/skills/demo", home);
	if (system(cmd)) {}

	/* a realistic skill: frontmatter with a folded description, then a long body */
	snprintf(cmd, sizeof(cmd),
		"{ printf -- '---\\nname: demo\\ndescription: >\\n  Does a demonstration thing.\\n"
		"  Use when the user asks for a demo.\\n---\\n\\n# Demo\\n'; "
		"for i in $(seq 1 120); do echo 'BODYLINE unique marker text for the body of the skill'; done; } > %s/.hako/skills/demo/SKILL.md",
		home);
	if (system(cmd)) {}

	char *saved_home = getenv("HOME");
	char *keep = saved_home ? strdup(saved_home) : NULL;
	setenv("HOME", home, 1);

	aiData d;
	clInitAI(&d);
	int n = hkLoadSkills(&d);
	ck(n == 1, "the skill is found");
	ckstr(d.system_prompt, "Does a demonstration thing.", "the description reaches the prompt");
	ckstr(d.system_prompt, "Use when the user asks for a demo.", "folded description lines are joined");
	ckstr(d.system_prompt, "read_skill(skill=\"demo\"", "the prompt says how to load the body");
	cknot(d.system_prompt, "BODYLINE", "the skill body is NOT inlined");
	size_t big_prompt = strlen(d.system_prompt);

	/* a small skill is still inlined whole: the round trip would cost more */
	snprintf(cmd, sizeof(cmd),
		"mkdir -p %s/.hako/skills/tiny && printf -- '---\\nname: tiny\\ndescription: >\\n  A small one.\\n---\\nSHORTBODY\\n' > %s/.hako/skills/tiny/SKILL.md",
		home, home);
	if (system(cmd)) {}
	free(d.system_prompt); d.system_prompt = NULL;
	n = hkLoadSkills(&d);
	ck(n == 2, "both skills are found");

	/* one installed from a repository is a folder, and :skill uninstall said there was none (12-26) */
	snprintf(cmd, sizeof cmd, "cd %s/.hako/skills && mkdir gone mine out && for i in 1 2 3 4 5; do echo x > gone/$i.md; done && "
	         "printf -- '---\\nname: gone\\ndescription: g\\n---\\n' > gone/SKILL.md && cp gone/SKILL.md mine/ && mkdir mine/notes && echo y > mine/notes/y && "
	         "cp gone/SKILL.md out/ && mv out ../out && ln -s ../out linked && echo z > ../keep.md", home);
	if (system(cmd)) {}
	hkHandleSlash(&d, ":skill uninstall gone");
	ckstr(d.history[d.history_count - 1], "uninstalled: gone", ":skill uninstall: a skill that is a folder");
	snprintf(cmd, sizeof cmd, "%s/.hako/skills/gone", home);
	ck(access(cmd, F_OK) != 0, ":skill uninstall: and the folder is gone");
	hkHandleSlash(&d, ":skill uninstall mine");
	snprintf(cmd, sizeof cmd, "%s/.hako/skills/mine/notes/y", home);
	ck(strstr(d.history[d.history_count - 1], "not all of mine") && access(cmd, F_OK) == 0, ":skill uninstall: a folder of someone's own in there stays");
	hkHandleSlash(&d, ":skill uninstall linked");
	snprintf(cmd, sizeof cmd, "%s/.hako/skills/linked", home);
	struct stat lk;
	int still = lstat(cmd, &lk) == 0;
	snprintf(cmd, sizeof cmd, "%s/.hako/out/SKILL.md", home);
	ck(!still && access(cmd, F_OK) == 0, ":skill uninstall: a link goes, and not what it leads to");
	hkHandleSlash(&d, ":skill uninstall ../keep");
	snprintf(cmd, sizeof cmd, "%s/.hako/keep.md", home);
	ckstr(d.history[d.history_count - 1], "no skill ../keep", ":skill uninstall: a name is a name");
	ck(access(cmd, F_OK) == 0, ":skill uninstall: and nothing outside the skills goes");
	snprintf(cmd, sizeof cmd, "rm -rf %s/.hako/skills/mine %s/.hako/out %s/.hako/keep.md", home, home, home);
	if (system(cmd)) {}
	hkPromptInvalidate();
	ck(hkLoadSkills(&d) == 2, ":skill uninstall: the others are still there");
	ckstr(d.system_prompt, "SHORTBODY", "a small skill is still inlined in full");
	printf("  (system prompt with 1 summarised skill: %zu bytes)\n", big_prompt);

	/* :use turns a skill into a mode — the full body must come back, with a
	   marker telling the model it applies to every reply, and the OTHER skills
	   must stay summarised. That is the whole point: one mode, not nine. */
	free(d.system_prompt); d.system_prompt = NULL;
	E.ai_active_skills = strdup("demo");
	n = hkLoadSkills(&d);
	ckstr(d.system_prompt, "BODYLINE", "an active skill is inlined in full");
	ckstr(d.system_prompt, "ACTIVE MODE", "an active skill is marked as a mode");
	ckstr(d.system_prompt, "A small one.", "inactive skills stay summarised");
	size_t active_prompt = strlen(d.system_prompt);

	/* switching it off returns to the summary */
	free(E.ai_active_skills); E.ai_active_skills = NULL;
	free(d.system_prompt); d.system_prompt = NULL;
	n = hkLoadSkills(&d);
	cknot(d.system_prompt, "BODYLINE", "switching the mode off drops the body again");
	printf("  (prompt with mode on: %zu bytes, off: %zu)\n", active_prompt, strlen(d.system_prompt));

	/* name matching tolerates a .md suffix on either side */
	E.ai_active_skills = strdup("demo.md");
	ck(hkSkillActive("demo") == 1, "active match ignores a .md suffix");
	free(E.ai_active_skills); E.ai_active_skills = strdup("other,demo");
	ck(hkSkillActive("demo") == 1, "active match handles a list");
	ck(hkSkillActive("dem") == 0, "active match is not a prefix match");
	free(E.ai_active_skills); E.ai_active_skills = NULL;

	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	free(d.system_prompt);
	pthread_mutex_destroy(&d.lock);
	snprintf(cmd, sizeof(cmd), "rm -rf %s", home);
	if (system(cmd)) {}
}

/* --- project context discovery: hako should be a drop-in in a repo that is
   already set up for another agent, not demand its own file --- */
static void context_file_tests(void) {
	char tmpl[] = "/tmp/hakoctxXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL ctx mkdtemp\n"); fails++; return; }
	char cmd[512];
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	setenv("HOME", dir, 1);
	if (chdir(dir)) {}

	aiData d;
	memset(&d, 0, sizeof(d));
	pthread_mutex_init(&d.lock, NULL);

	/* nothing present: no context block at all */
	hkLoadSkills(&d);
	cknot(d.system_prompt, "project context", "no context file, no context block");
	free(d.system_prompt); d.system_prompt = NULL;

	snprintf(cmd, sizeof(cmd), "mkdir -p %s/.claude && printf 'INNERMARKER\\n' > %s/.claude/CLAUDE.md", dir, dir);
	if (system(cmd)) {}
	hkLoadSkills(&d);
	ckstr(d.system_prompt, "INNERMARKER", ".claude/CLAUDE.md is read");
	free(d.system_prompt); d.system_prompt = NULL;

    /* CLAUDE.md alone is picked up */
	snprintf(cmd, sizeof(cmd), "printf 'CLAUDEMARKER\\n' > %s/CLAUDE.md", dir);
	if (system(cmd)) {}
	hkLoadSkills(&d);
	ckstr(d.system_prompt, "CLAUDEMARKER", "CLAUDE.md is read");
	ckstr(d.system_prompt, "CLAUDE.md (project context)", "the header names the file it came from");
	cknot(d.system_prompt, "INNERMARKER", "CLAUDE.md goes before .claude/CLAUDE.md");
	free(d.system_prompt); d.system_prompt = NULL;

	/* AGENTS.md outranks CLAUDE.md */
	snprintf(cmd, sizeof(cmd), "printf 'AGENTSMARKER\\n' > %s/AGENTS.md", dir);
	if (system(cmd)) {}
	hkLoadSkills(&d);
	ckstr(d.system_prompt, "AGENTSMARKER", "AGENTS.md is preferred over CLAUDE.md");
	cknot(d.system_prompt, "CLAUDEMARKER", "only one context file is loaded, not both");
	free(d.system_prompt); d.system_prompt = NULL;

	/* hako's own file comes first, and the shared one with it */
	snprintf(cmd, sizeof(cmd), "mkdir -p %s/.hako && printf 'HAKOMARKER\\n' > %s/.hako/HAKO.md", dir, dir);
	if (system(cmd)) {}
	hkLoadSkills(&d);
	const char *own = d.system_prompt ? strstr(d.system_prompt, "# HAKO.md (project context)\n\nHAKOMARKER") : NULL;
	ck(own != NULL, "HAKO.md is read");
	ckstr(own ? own : "", "# AGENTS.md (project context)\n\nAGENTSMARKER", "and AGENTS.md after it");
	cknot(d.system_prompt, "CLAUDEMARKER", "one shared file is loaded, not two");
	free(d.system_prompt); d.system_prompt = NULL;

	snprintf(cmd, sizeof(cmd), "mkdir %s/off && mv %s/AGENTS.md %s/CLAUDE.md %s/off", dir, dir, dir, dir);
	if (system(cmd)) {}
	hkLoadSkills(&d);
	ckstr(d.system_prompt, "HAKOMARKER", ".hako/HAKO.md is read beside .claude/CLAUDE.md");
	ckstr(d.system_prompt, "INNERMARKER", ".claude/CLAUDE.md is read beside .hako/HAKO.md");
	free(d.system_prompt); d.system_prompt = NULL;

	snprintf(cmd, sizeof(cmd), "cp %s/.claude/CLAUDE.md %s/.hako/HAKO.md", dir, dir);
	if (system(cmd)) {}
	hkLoadSkills(&d);
	own = d.system_prompt ? strstr(d.system_prompt, "INNERMARKER") : NULL;
	ck(own && !strstr(own + 1, "INNERMARKER"), "a copy of the shared notes goes up once");
	free(d.system_prompt); d.system_prompt = NULL;
	snprintf(cmd, sizeof(cmd), "mv %s/off/AGENTS.md %s/off/CLAUDE.md %s && rmdir %s/off", dir, dir, dir, dir);
	if (system(cmd)) {}

	snprintf(cmd, sizeof(cmd), "printf '# HAKO.md\\n\\nProject context for hako-code. Add notes/instructions/rules here. "
		"Loaded as system prompt context when present.\\n' > %s/.hako/HAKO.md", dir);
	if (system(cmd)) {}
	hkLoadSkills(&d);
	ckstr(d.system_prompt, "AGENTSMARKER", "the placeholder :trust used to write hides nothing");
	free(d.system_prompt); d.system_prompt = NULL;
	snprintf(cmd, sizeof(cmd), "rm -rf %s/.hako/HAKO.md", dir);
	if (system(cmd)) {}
	hkGrantProjectTrust();
	hkLoadSkills(&d);
	ckstr(d.system_prompt, "AGENTSMARKER", "a trusted folder's notes are read");
	free(d.system_prompt); d.system_prompt = NULL;

	/* a binary file must be refused, not pasted into the prompt */
	snprintf(cmd, sizeof(cmd), "rm -f %s/.hako/HAKO.md %s/AGENTS.md && printf 'bin\\000\\001stuff' > %s/CLAUDE.md", dir, dir, dir);
	if (system(cmd)) {}
	hkLoadSkills(&d);
	cknot(d.system_prompt, "stuff", "a binary context file is skipped");
	free(d.system_prompt);

	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	pthread_mutex_destroy(&d.lock);
	if (chdir("/tmp") == 0) { snprintf(cmd, sizeof(cmd), "rm -rf %s", dir); if (system(cmd)) {} }
}

/* --- Agent Skills: multi-root discovery. A repo already carrying skills for
   another client should work as-is, and project-local must win a name clash. --- */
static void skill_roots_tests(void) {
	char tmpl[] = "/tmp/hakorootsXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL roots mkdtemp\n"); fails++; return; }
	char cmd[1400];
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	setenv("HOME", dir, 1);
	if (chdir(dir)) {}

	snprintf(cmd, sizeof(cmd),
		"mkdir -p %s/.claude/skills/fromclaude %s/.hako/skills/fromproject %s/.hako/skills/dupe %s/.claude/skills/dupe && "
		"printf -- '---\\nname: fromclaude\\ndescription: >\\n  A skill that lives in the Claude Code directory.\\n---\\nCLAUDEBODY\\n' > %s/.claude/skills/fromclaude/SKILL.md && "
		"printf -- '---\\nname: fromproject\\ndescription: >\\n  A skill in the project hako directory.\\n---\\nPROJBODY\\n' > %s/.hako/skills/fromproject/SKILL.md && "
		"printf -- '---\\nname: dupe\\ndescription: >\\n  PROJECT WINS this clash.\\n---\\nBODY\\n' > %s/.hako/skills/dupe/SKILL.md && "
		"printf -- '---\\nname: dupe\\ndescription: >\\n  CLAUDE LOSES this clash.\\n---\\nBODY\\n' > %s/.claude/skills/dupe/SKILL.md",
		dir, dir, dir, dir, dir, dir, dir, dir);
	if (system(cmd)) {}
	/* the vendor-neutral root, and a one-file copy of a folder skill */
	snprintf(cmd, sizeof(cmd),
		"mkdir -p %s/.agents/skills/agentsone %s/.agents/skills/dupe && "
		"printf -- '---\\nname: agentsone\\ndescription: >\\n  From the AGENTS ROOT.\\n---\\nB\\n' > %s/.agents/skills/agentsone/SKILL.md && "
		"printf -- '---\\nname: dupe\\ndescription: >\\n  AGENTS LOSES too.\\n---\\nB\\n' > %s/.agents/skills/dupe/SKILL.md && "
		"printf -- '---\\nname: fromclaude\\ndescription: >\\n  FLAT COPY LOSES.\\n---\\nB\\n' > %s/.agents/skills/fromclaude.md",
		dir, dir, dir, dir, dir);
	if (system(cmd)) {}

	aiData d;
	memset(&d, 0, sizeof(d));
	pthread_mutex_init(&d.lock, NULL);
	int n = hkLoadSkills(&d);
	ck(n == 4, "skills load from every root, deduped by name");
	ckstr(d.system_prompt, "AGENTS ROOT", "a .agents/skills skill is picked up");
	cknot(d.system_prompt, "AGENTS LOSES", "a skill in two roots loads once, the nearest wins");
	cknot(d.system_prompt, "FLAT COPY LOSES", "x.md and x/ are the same skill");
	hkPromptInvalidate();
	hkSkillScan();
	int seen_agents = 0, dupes = 0;
	for (int i = 0; i < hk_skill_n; i++) { if (!strcmp(hk_skill_names[i], "agentsone")) seen_agents++; if (!strcmp(hk_skill_names[i], "dupe")) dupes++; }
	ck(seen_agents == 1 && dupes == 1, "the /<skill> list has each skill once");
	/* one named like a command of hako's own was nowhere: not in :skills, and :use said there was none (12-26) */
	snprintf(cmd, sizeof cmd, "mkdir -p %s/.hako/skills/memory && printf -- '---\\nname: memory\\ndescription: >\\n  Remembers things.\\n---\\nM\\n' > %s/.hako/skills/memory/SKILL.md", dir, dir);
	if (system(cmd)) {}
	aiData c; clInitAI(&c);
	hkPromptInvalidate();
	int cmds = hkCmdCount(), at = hkCmdFind("memory", 6);
	ck(hk_skill_n == 5 && cmds == HK_NCMDS + 4 && at >= 0 && at < HK_NCMDS, "a skill named like a command is on the list, and /memory stays the command's");
	hkHandleSlash(&c, ":skills");
	int told = 0, slash = 0;
	for (int i = 0; i < c.history_count; i++) { told += strstr(c.history[i], ":use memory") != NULL; slash += strstr(c.history[i], "/agentsone") != NULL; }
	ck(told == 1 && slash == 1, ":skills says how each one is turned on");
	hkHandleSlash(&c, ":use memory");
	ck(E.ai_active_skills && !strcmp(E.ai_active_skills, "memory"), "and :use turns it on");
	hkHandleSlash(&c, ":use none");
	/* a local model's prompt holds only the skills that are on, and the count after a change was taken from it */
	enum aiProviderType was = E.ai_provider_type;
	E.ai_provider_type = AI_PROVIDER_MITHRAEUM;
	hkHandleSlash(&c, ":skills reload");
	ckstr(c.history[c.history_count - 1], "reloaded 5 skill", "the count is the skills there are, with a local model too");
	E.ai_provider_type = was;
	aiFreeMessages(&c);
	E.ai_auto_approve = 1;
	char *rs = hkExecTool("read_skill", "{\"skill\":\"agentsone\",\"path\":\"SKILL.md\"}");
	ckstr(rs, "AGENTS ROOT", "read_skill finds a skill outside ~/.hako/skills");
	free(rs);
	ckstr(d.system_prompt, "Claude Code directory", "a .claude/skills skill is picked up");
	ckstr(d.system_prompt, "project hako directory", "a project .hako/skills skill is picked up");
	ckstr(d.system_prompt, "PROJECT WINS", "project-local wins a name clash");
	cknot(d.system_prompt, "CLAUDE LOSES", "the shadowed copy is not loaded twice");
	free(d.system_prompt);
	pthread_mutex_destroy(&d.lock);

	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	if (chdir("/tmp") == 0) { snprintf(cmd, sizeof(cmd), "rm -rf %s", dir); if (system(cmd)) {} }
}

/* --- owner/repo[/path] parsing and the JSON array walker behind tap install --- */
static void tap_parse_tests(void) {
	char o[128], r[128], p[512];
	ck(hkParseRepoSpec("NousResearch/hermes-agent", o, sizeof o, r, sizeof r, p, sizeof p) == 0
	   && !strcmp(o, "NousResearch") && !strcmp(r, "hermes-agent") && !*p,
	   "owner/repo parses with an empty path");
	ck(hkParseRepoSpec("a/b/skills/k8s", o, sizeof o, r, sizeof r, p, sizeof p) == 0
	   && !strcmp(p, "skills/k8s"), "owner/repo/path keeps the path");
	ck(hkParseRepoSpec("https://example.com/x.md", o, sizeof o, r, sizeof r, p, sizeof p) != 0,
	   "a URL is not treated as a repo spec");
	ck(hkParseRepoSpec("a/b/../../etc", o, sizeof o, r, sizeof r, p, sizeof p) != 0,
	   "a path that climbs out is refused");
	ck(hkParseRepoSpec("a/b//etc", o, sizeof o, r, sizeof r, p, sizeof p) == 0,
	   "a doubled slash is harmless");
	ck(hkParseRepoSpec("noslash", o, sizeof o, r, sizeof r, p, sizeof p) != 0,
	   "a bare word is refused");
	ck(hkParseRepoSpec("a;rm -rf/b", o, sizeof o, r, sizeof r, p, sizeof p) != 0,
	   "shell characters in the owner are refused");

	/* the contents API nests _links inside every entry, so the walker has to be
	   depth-aware or it stops inside the first object */
	const char *arr =
		"[{\"name\":\"SKILL.md\",\"type\":\"file\",\"download_url\":\"https://x/1\","
		"\"_links\":{\"self\":\"a\",\"git\":\"b\"}},"
		"{\"name\":\"scripts\",\"type\":\"dir\",\"download_url\":null,"
		"\"_links\":{\"self\":\"c\"}}]";
	const char *cur = arr;
	size_t len = 0;
	int count = 0;
	const char *obj;
	char first_name[64] = "", second_type[64] = "";
	while ((obj = hkJsonArrayNext(&cur, &len)) != NULL) {
		char *slice = malloc(len + 1);
		memcpy(slice, obj, len); slice[len] = '\0';
		char *nm = hkExtractJsonString(slice, "name");
		char *ty = hkExtractJsonString(slice, "type");
		if (count == 0 && nm) snprintf(first_name, sizeof first_name, "%s", nm);
		if (count == 1 && ty) snprintf(second_type, sizeof second_type, "%s", ty);
		free(nm); free(ty); free(slice);
		count++;
	}
	ck(count == 2, "the array walker finds both entries past nested objects");
	ck(!strcmp(first_name, "SKILL.md"), "first entry reads correctly");
	ck(!strcmp(second_type, "dir"), "second entry reads correctly");
}

/* --- the task list: harness-held state for long jobs, kept in the system
   prompt so a compaction cannot fold it away --- */
static void todo_tests(void) {
	int total = 0, done = 0;
	/* whatever shape the model emits, one canonical form comes out */
	char *n = hkTodoNormalize(
		"1. [x] read the parser\n"
		"  - [ ] fix the off-by-one\n"
		"* [X] add a test\n"
		"plain line with no marker\n"
		"\n", &total, &done);
	ck(n != NULL, "normalize returns a list");
	ck(total == 4, "every item is kept");
	ck(done == 2, "done items are counted, case-insensitively");
	ckstr(n, "[x] read the parser", "numbering is stripped");
	ckstr(n, "[ ] fix the off-by-one", "bullets and indent are stripped");
	ckstr(n, "[ ] plain line with no marker", "an unmarked line defaults to pending");
	cknot(n, "1.", "the original numbering does not survive");
	free(n);

	/* the whole point: it rides in the system prompt, not the conversation */
	char tmpl[] = "/tmp/hakotodoXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL todo mkdtemp\n"); fails++; return; }
	char cmd[256];
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	setenv("HOME", dir, 1);
	if (chdir(dir)) {}

	aiData d;
	memset(&d, 0, sizeof(d));
	pthread_mutex_init(&d.lock, NULL);

	hkLoadSkills(&d);
	cknot(d.system_prompt, "Current task list", "no list, no section in the prompt");
	free(d.system_prompt); d.system_prompt = NULL;

	hk_todo = hkTodoNormalize("[ ] ship the release\n[x] write the tests\n", NULL, NULL);
	hkLoadSkills(&d);
	ckstr(d.system_prompt, "# Current task list", "the list is injected into the system prompt");
	ckstr(d.system_prompt, "[ ] ship the release", "pending items appear");
	ckstr(d.system_prompt, "[x] write the tests", "finished items appear");

	/* compaction folds messages; the list must be untouched by it */
	d.system_prompt = d.system_prompt;
	for (int i = 0; i < 24; i++) {
		char m[4200];
		memset(m, 'y', sizeof(m) - 1); m[sizeof(m) - 1] = '\0';
		aiPushMessage(&d, i % 2 ? "assistant" : "user", m);
	}
	int folded = hkCompactHistory(&d, NULL);
	ck(folded > 0, "the conversation compacts");
	ckstr(d.system_prompt, "[ ] ship the release", "the task list survives compaction");

	for (int i = 0; i < d.message_count; i++) { free(d.messages[i].role); free(d.messages[i].content); }
	free(d.messages); free(d.system_prompt);
	free(hk_todo); hk_todo = NULL;
	pthread_mutex_destroy(&d.lock);
	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	if (chdir("/tmp") == 0) { snprintf(cmd, sizeof(cmd), "rm -rf %s", dir); if (system(cmd)) {} }
}

/* --- one writer at a time: a hako does not write over a file that changed since
   it read it (another hako, or the user), and two never write at once --- */
static void guard_tests(void) {
	char tmpl[] = "/tmp/hakoguardXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL guard mkdtemp\n"); fails++; return; }
	char cmd[512], proj[PATH_MAX], f[PATH_MAX + 16];
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	setenv("HOME", dir, 1);
	snprintf(proj, sizeof proj, "%s/work", dir);
	snprintf(cmd, sizeof cmd, "mkdir -p %s", proj);
	if (system(cmd)) {}
	if (chdir(proj)) {}
	hkGrantProjectTrust();
	E.ai_auto_approve = 1;
	snprintf(f, sizeof f, "%s/notes.txt", proj);
	hk_fs_write(f, "one\ntwo\nthree\n", 14, 0);

	char *r = hkExecTool("read_file", "{\"path\":\"notes.txt\"}"); free(r);
	r = hkExecTool("write_file", "{\"path\":\"notes.txt\",\"content\":\"one\\ntwo\\nthree\\nfour\\n\"}");
	ckstr(r, "wrote", "a write after this hako's own read goes through"); free(r);
	r = hkExecTool("write_file", "{\"path\":\"notes.txt\",\"content\":\"one\\ntwo\\nthree\\nfour\\nfive\\n\"}");
	ckstr(r, "wrote", "and after its own write, without reading again"); free(r);

	hk_fs_write(f, "ONE (theirs)\n", 13, 0);                  /* another hako changes it */
	r = hkExecTool("write_file", "{\"path\":\"notes.txt\",\"content\":\"mine\\n\"}");
	ckstr(r, "changed since you last read it", "a whole-file write over a change made since is refused");
	free(r);
	char *now = hkReadFileAll(f, 4096);
	ck(now && !strcmp(now, "ONE (theirs)\n"), "and the other's change is kept"); free(now);
	r = hkExecTool("edit_lines", "{\"path\":\"notes.txt\",\"start\":1,\"new\":\"mine\"}");
	ckstr(r, "changed since you last read it", "so is a line-number edit"); free(r);
	r = hkExecTool("edit_file", "{\"path\":\"notes.txt\",\"old\":\"ONE (theirs)\",\"new\":\"ONE (theirs, then mine)\"}");
	ckstr(r, "wrote", "an edit of an exact snippet that is still there goes through"); free(r);
	hk_fs_write(f, "changed again\n", 14, 0);
	r = hkExecTool("read_file", "{\"path\":\"notes.txt\"}"); free(r);
	r = hkExecTool("write_file", "{\"path\":\"notes.txt\",\"content\":\"mine, on what it holds\\n\"}");
	ckstr(r, "wrote", "read again, the write goes through"); free(r);
	/* a small model copied the receipt of an earlier write back as the body (2026-11-17) */
	r = hkExecTool("write_file", "{\"path\":\"notes.txt\",\"content\":\"(wrote 1767 bytes to notes.txt)\\n\"}");
	ckstr(r, "nothing written", "a write whose body is an old write's receipt is refused"); free(r);
	r = hkExecTool("edit_file", "{\"path\":\"notes.txt\",\"old\":\"mine, on what it holds\",\"new\":\"(wrote 40 bytes)\"}");
	ckstr(r, "nothing written", "so is an edit to one"); free(r);
	now = hkReadFileAll(f, 4096);
	ck(now && !strcmp(now, "mine, on what it holds\n"), "and the file keeps its text"); free(now);
	r = hkExecTool("write_file", "{\"path\":\"log.txt\",\"content\":\"(wrote 3 bytes to x) then more\\n\"}");
	ckstr(r, "wrote", "a body that only starts like one is written"); free(r);
	r = hkExecTool("write_file", "{\"path\":\"fresh.txt\",\"content\":\"new\\n\"}");
	ckstr(r, "new file", "a file this hako never read is written as before"); free(r);
	/* 12-24: a file it had written or read, gone since, was turned down as changed until hako
	   started again, while reading it said there is no such file */
	snprintf(f, sizeof f, "%s/gone.txt", proj);
	r = hkExecTool("write_file", "{\"path\":\"gone.txt\",\"content\":\"one\\n\"}"); free(r);
	remove(f);
	r = hkExecTool("write_file", "{\"path\":\"gone.txt\",\"content\":\"two\\n\"}");
	ckstr(r, "new file", "a file it wrote, deleted since, can be made again"); free(r);
	r = hkExecTool("read_file", "{\"path\":\"gone.txt\"}"); free(r);
	remove(f);
	r = hkExecTool("write_file", "{\"path\":\"gone.txt\",\"content\":\"three\\n\"}");
	ckstr(r, "new file", "and so can one it read"); free(r);
	remove(f);
	hk_fs_write(f, "theirs\n", 7, 0);
	r = hkExecTool("write_file", "{\"path\":\"gone.txt\",\"content\":\"four\\n\"}");
	ckstr(r, "changed since you last read it", "one that came back with another text is still kept from it"); free(r);

	/* the lock: while another holds the folder's write lock, a write waits for it */
	char dirst[PATH_MAX], lk[PATH_MAX + 16];
	if (hkProjectStateDir(dirst, sizeof dirst)) {
		snprintf(lk, sizeof lk, "%s/write.lock", dirst);
		int pfd[2];
		if (pipe(pfd) == 0) {
			pid_t c = fork();
			if (c == 0) {
				int fd = open(lk, O_RDWR | O_CREAT, 0600);
				flock(fd, LOCK_EX);
				if (write(pfd[1], "x", 1) < 0) {}
				usleep(900000);
				_exit(0);
			}
			char x;
			if (read(pfd[0], &x, 1) < 0) {}
			long t0 = hk_time_ms();
			r = hkExecTool("write_file", "{\"path\":\"fresh.txt\",\"content\":\"after the other\\n\"}");
			long waited = hk_time_ms() - t0;
			ckstr(r, "wrote", "a write while another hako writes still lands");
			ck(waited >= 600, "after the other one is done: the two never write at once");
			free(r);
			waitpid(c, NULL, 0);
			close(pfd[0]); close(pfd[1]);
		}
	}
	E.ai_auto_approve = 0;
	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	if (chdir("/tmp") == 0) { snprintf(cmd, sizeof(cmd), "rm -rf %s", dir); if (system(cmd)) {} }
}

/* --- memory: the thing that makes it grow across sessions. Project beats
   global, and it rides in the system prompt so compaction cannot lose it. --- */
static void memory_tests(void) {
	char tmpl[] = "/tmp/hakomemXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL mem mkdtemp\n"); fails++; return; }
	char cmd[512];
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	setenv("HOME", dir, 1);
	/* The project must NOT be the home directory, or ~/.hako/memory and
	   ./.hako/memory are the same path and the scoping test proves nothing. */
	char proj[PATH_MAX];
	snprintf(proj, sizeof(proj), "%s/work", dir);
	snprintf(cmd, sizeof(cmd), "mkdir -p %s", proj);
	if (system(cmd)) {}
	if (chdir(proj)) {}
	hkGrantProjectTrust();
	E.ai_auto_approve = 1;

	aiData d;
	memset(&d, 0, sizeof(d));
	pthread_mutex_init(&d.lock, NULL);

	hkLoadSkills(&d);
	cknot(d.system_prompt, "What you already know", "no memories, no section");
	free(d.system_prompt); d.system_prompt = NULL;

	char *r = hkExecTool("remember",
		"{\"title\":\"Build command\",\"text\":\"This project builds with make all, not make.\"}");
	ckstr(r, "remembered", "the remember tool saves");
	ckstr(r, "build-command", "the title becomes a readable slug");
	free(r);

	r = hkExecTool("remember",
		"{\"title\":\"Editor pref\",\"text\":\"User prefers tabs.\",\"global\":1}");
	ckstr(r, "global", "a global memory is saved globally");
	free(r);

	hkLoadSkills(&d);
	ckstr(d.system_prompt, "What you already know", "memories reach the system prompt");
	ckstr(d.system_prompt, "make all, not make", "the project memory is present");
	ckstr(d.system_prompt, "User prefers tabs", "the global memory is present");
	ckstr(d.system_prompt, "(project)", "memories are labelled by scope");

	/* survives a fold of the conversation, same as the task list */
	for (int i = 0; i < 24; i++) {
		char m[4200];
		memset(m, 'z', sizeof(m) - 1); m[sizeof(m) - 1] = '\0';
		aiPushMessage(&d, i % 2 ? "assistant" : "user", m);
	}
	ck(hkCompactHistory(&d, NULL) > 0, "the conversation compacts");
	ckstr(d.system_prompt, "make all, not make", "memory survives compaction");

	/* files on disk, one fact each, editable by hand */
	snprintf(cmd, sizeof(cmd), "test -f %s/.hako/memory/build-command.md", proj);
	ck(system(cmd) == 0, "a project memory is one file in the project .hako/memory");
	snprintf(cmd, sizeof(cmd), "test -f %s/.hako/memory/editor-pref.md", proj);
	ck(system(cmd) != 0, "a global memory does NOT land in the project directory");
	snprintf(cmd, sizeof(cmd), "test -f %s/.hako/memory/editor-pref.md", dir);
	ck(system(cmd) == 0, "a global memory lands under HOME");

	/* several hakos share one memory: each note says which saved it */
	snprintf(hk_agent_name, sizeof hk_agent_name, "sho");
	r = hkExecTool("remember", "{\"title\":\"Test runner\",\"text\":\"Run make test before a push.\"}");
	free(r);
	{
		char p[PATH_MAX];
		snprintf(p, sizeof p, "%s/.hako/memory/test-runner.md", proj);
		char *b = hkReadFileAll(p, 4096);
		ck(b && !strncmp(b, "<!-- by sho \xC2\xB7 ", 15) && strstr(b, "-->\nRun make test before a push."), "a note's first line says which hako saved it, with its model");
		free(b);
	}
	int mc = 0;
	char *mem = hkMemCollect(&mc);
	ckstr(mem, "(project, from sho) Run make test before a push.", "the model is told who saved a note");
	cknot(mem, "<!--", "and never sees the marker itself");
	ckstr(mem, "(project) This project builds with make all", "a note from before keeps its plain label");
	free(mem);
	snprintf(hk_agent_name, sizeof hk_agent_name, "gpt");
	r = hkExecTool("remember", "{\"title\":\"Test runner\",\"text\":\"Run make check, it runs the tests too.\"}");
	free(r);
	mem = hkMemCollect(&mc);
	ckstr(mem, "(project, from gpt) Run make check", "another hako's update to a note says it is from that one");
	cknot(mem, "make test before a push", "and replaces the old text");
	free(mem);
	hk_agent_name[0] = '\0';

	/* a slug cannot escape the directory */
	r = hkExecTool("remember", "{\"title\":\"../../etc/passwd\",\"text\":\"nope\"}");
	free(r);
	snprintf(cmd, sizeof(cmd), "test -f %s/etc/passwd", proj);
	ck(system(cmd) != 0, "a title cannot climb out of the memory directory");

	for (int i = 0; i < d.message_count; i++) { free(d.messages[i].role); free(d.messages[i].content); }
	free(d.messages); free(d.system_prompt);
	pthread_mutex_destroy(&d.lock);
	E.ai_auto_approve = 0;
	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	if (chdir("/tmp") == 0) { snprintf(cmd, sizeof(cmd), "rm -rf %s", dir); if (system(cmd)) {} }
}

/* --- rendering: cell widths, wrapping, markdown. The phone is the reason this
   matters — at 34 columns unwrapped output loses its gutter and the transcript
   becomes one left-aligned wall. --- */
static void render_tests(void) {
	/* cell width: CJK and fullwidth are two cells, escapes are zero */
	ck(clCellWidth("abc") == 3, "ascii is one cell each");
	ck(clCellWidth("\xE7\xAE\xB1") == 2, "a CJK glyph is two cells");
	ck(clCellWidth("\xE7\xAE\xB1 hako") == 7, "mixed width measures correctly");
	ck(clCellWidth("\x1b[1mbold\x1b[0m") == 4, "ANSI escapes cost no cells");
	ck(clCellWidth("\xE2\xA0\x8B") == 1, "braille stays one cell (Unicode width)");

	/* clipping respects cells and escapes */
	char buf[64];
	snprintf(buf, sizeof buf, "%s", "\xE7\xAE\xB1\xE7\xAE\xB1\xE7\xAE\xB1");
	clClipToCells(buf, 4);
	ck(clCellWidth(buf) == 4, "clip lands on a cell boundary, not a byte one");

	snprintf(buf, sizeof buf, "%s", "\x1b[1mabcdef\x1b[0m");
	clClipToCells(buf, 3);
	ck(clCellWidth(buf) == 3, "clip counts cells through escapes");

	/* markdown blocks */
	char out[512];
	clRenderMarkdownInline("# Heading", out, sizeof out);
	ckstr(out, "Heading", "heading text survives");
	cknot(out, "#", "heading hashes are stripped");

	clRenderMarkdownInline("- [ ] pending", out, sizeof out);
	ckstr(out, "\xE2\x97\x8B", "an unchecked task renders as a circle");
	cknot(out, "[ ]", "the raw checkbox is gone");

	clRenderMarkdownInline("- [x] done", out, sizeof out);
	ckstr(out, "\xE2\x9C\x93", "a checked task renders as a tick");

	clRenderMarkdownInline("3. third", out, sizeof out);
	ckstr(out, "3.", "an ordered marker keeps its number");
	ckstr(out, "third", "ordered item text survives");

	clRenderMarkdownInline("- plain bullet", out, sizeof out);
	ckstr(out, "\xC2\xB7", "a plain bullet renders as a middot");

    clRenderMarkdownInline("---", out, sizeof out);
	ckstr(out, "\xE2\x94\x80", "a horizontal rule draws a rule");

	clRenderMarkdownInline("| tool | purpose |", out, sizeof out);
	ckstr(out, "tool", "a table row keeps its first cell");
	ckstr(out, "purpose", "a table row keeps its later cells");
	cknot(out, "|", "the outer and inner pipes are gone");

	clRenderMarkdownInline("|---|:--:|", out, sizeof out);
	cknot(out, "-|-", "a table separator row is not printed as punctuation");
	ckstr(out, "\xE2\x94\x80", "it becomes a rule");

	clRenderMarkdownInline("see [the docs](https://example.com) for more", out, sizeof out);
	ckstr(out, "the docs", "a link keeps its text");
	ckstr(out, "https://example.com", "a link keeps its target");
	cknot(out, "](", "the markdown link punctuation is gone");

	clRenderMarkdownInline("an [unclosed link( stays put", out, sizeof out);
	ckstr(out, "unclosed link", "a malformed link is left alone rather than eaten");

	clRenderMarkdownInline("has **bold** and `code`", out, sizeof out);
	ckstr(out, "bold", "inline bold survives");
	ckstr(out, "code", "inline code survives");

	/* the streaming line buffer must split exactly on newlines */
	clStreamLine sl;
	memset(&sl, 0, sizeof sl);
	ck(sl.len == 0, "stream buffer starts empty");
	clStreamPush(&sl, "par");
	ck(sl.open == 0 && sl.parked == 1 && cl_out_depth == 0,
	   "after a delta the bracket is released again: the bar is UP between deltas");
	clStreamPush(&sl, "tial");
	ck(sl.len == 7, "partial chunks accumulate without emitting");
	clStreamPush(&sl, " line\n");
	ck(sl.len == 0, "a newline flushes the buffered line");
	ck(sl.shown == 0, "the echoed partial was withdrawn before the rendered line");
	clStreamPush(&sl, "trailing");
	ck(sl.len == 8, "text after the newline starts a new line");
	clStreamEnd(&sl);
	ck(sl.len == 0, "end empties the buffer");
	ck(sl.open == 0 && cl_out_depth == 0, "end leaves no bracket open");
	clStreamEnd(&sl);
	ck(cl_out_depth == 0, "a second end is a no-op");
}

/* --- model catalog: a wrong context window makes compaction fire early on a
   model with room to spare, and a missing price row silently misprices a run --- */
/* --- auto-orient: fires on a request about the project, never on chatter --- */
static void orient_tests(void) {
	ck( hkLooksActionable("fix the build"), "imperative at the start fires");
	ck( hkLooksActionable("can you add a readme"), "softener + verb fires");
	ck( hkLooksActionable("what's in styles.css"), "a file extension fires");
	ck( hkLooksActionable("lets list the files here"), "lets + verb fires");
	ck(!hkLooksActionable("you're a mithraeum model running inside your own agent and running on your own engine. how cool."),
	   "\"running\" mid-sentence does NOT fire (the unprompted list_dir/read_file spree)");
	ck(!hkLooksActionable("hey buddy"), "greeting does not fire");
	ck(!hkLooksActionable("this is so solid"), "praise does not fire");
	ck(!hkLooksActionable("i'll check back later"), "\"check\" mid-sentence does not fire");
	ck(!hkLooksActionable("what is a makefile"), "a question about a concept does not fire");
}

/* The orphan </tool_call>: observed live against anthropic on iSh, three of
   five tool turns. The model drops the OPENING tag, every downstream stage
   keys off it, and the turn ends having done nothing. */
static void orphan_tool_close_tests(void) {
	char *r = hkNormalizeToolDialect(
		"\n{\"name\": \"run_shell\", \"arguments\": {\"cmd\": \"uname -a\"}}\n</tool_call>");
	ck(r != NULL, "orphan </tool_call> is repaired");
	if (r) {
		ck(strstr(r, "<tool_call>") != NULL, "the opening tag is put back");
		ck(hkHasToolBlock(r), "the repaired text passes the tool-branch gate");
		free(r);
	}

	/* a well-formed call must come back untouched (NULL = no change) */
	r = hkNormalizeToolDialect("<tool_call>\n{\"name\": \"list_dir\"}\n</tool_call>");
	ck(r == NULL, "a well-formed call is not rewritten");
	free(r);

	/* prose that merely mentions the tag is NOT a tool call */
	r = hkNormalizeToolDialect("the parser looks for </tool_call> at the end.");
	ck(r == NULL, "prose containing the close tag is left alone");
	free(r);

	/* no name key -> not a tool object */
	r = hkNormalizeToolDialect("{\"x\": 1}</tool_call>");
	ck(r == NULL, "an object with no name is not repaired");
	free(r);
}

/* Anthropic reports a transient overload as an SSE error EVENT, which the
   delta loop ignored -> "empty response" with no cause and no retry. */
static void stream_error_tests(void) {
	static const char *const busy[] = {
		"data: {\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\"}}",
		"{\"type\": \"error\", \"error\": {\"type\": \"api_error\"}}",
		"{\"type\":\"error\",\"error\":{\"type\":\"timeout_error\",\"message\":\"Request timed out\"}}",
		"[{\"error\":{\"code\":503,\"message\":\"The model is busy. Please try again later.\",\"status\":\"UNAVAILABLE\"}}]",
		"{\"error\":{\"message\":\"The server had an error\",\"type\":\"server_error\",\"param\":null,\"code\":null}}",
		"{\"error\":{\"message\":\"Provider returned error\",\"code\":502}}",
		"data: {\"type\":\"response.failed\",\"response\":{\"error\":{\"code\":\"server_is_overloaded\"}}}",
		"<html><head><title>502 Bad Gateway</title></head></html>",
	};
	static const char *const mine[] = {
		"", "data: {\"type\":\"content_block_delta\"}",
		"{\"type\":\"error\",\"error\":{\"type\":\"not_found_error\",\"message\":\"model: claude-nope\"}}",
		"{\"type\":\"error\",\"error\":{\"type\":\"authentication_error\",\"message\":\"invalid x-api-key\"}}",
		"{\"type\":\"error\",\"error\":{\"type\":\"invalid_request_error\",\"message\":\"max_tokens: too large\"}}",
		"{\"error\":{\"message\":\"No such model\",\"code\":404}}",
	};
	int said = 0, wrong = 0;
	for (size_t i = 0; i < sizeof busy / sizeof *busy; i++) said += hkServerBusy(busy[i]);
	for (size_t i = 0; i < sizeof mine / sizeof *mine; i++) wrong += hkServerBusy(mine[i]);
	ck(said == (int)(sizeof busy / sizeof *busy), "a server that is busy or fell over is known, whoever's it is");
	ck(wrong == 0 && !hkServerBusy(NULL), "a request it turned down is not: asking again would get the same");

	/* a router says inside the stream, after a 200, that its provider fell over: a turn ended there without a word */
	hkSseAcc a;
	int api_err;
	memset(&a, 0, sizeof(a));
	free(hkSseFeed(&a, "data: {\"choices\":[{\"index\":0,\"delta\":{\"role\":\"assistant\",\"content\":\"\"},\"finish_reason\":null}],\"error\":null}"));
	ck(!a.error, "a chunk with no error in it is none");
	free(hkSseFeed(&a, "data: {\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"c1\",\"function\":{\"name\":\"write_file\",\"arguments\":\"{\\\"path\\\": \\\"a\"}}]}}]}"));
	free(hkSseFeed(&a, "data: {\"id\":\"g1\",\"error\":{\"code\":502,\"message\":\"Provider disconnected\"},\"choices\":[{\"index\":0,\"delta\":{\"content\":\"\"},\"finish_reason\":\"error\"}]}"));
	char *body = hkSseFinish(&a), *said_it = aiExtractResponse(body, AI_PROVIDER_OPENAI, &api_err);
	ck(api_err && said_it && strstr(said_it, "Provider disconnected") && hkServerBusy(body), "an error inside the stream is the reply when no words came");
	ck(body && !strstr(body, "tool_calls"), "and a call it broke off is not run");
	free(body); free(said_it); hkSseFree(&a);
	memset(&a, 0, sizeof(a));
	free(hkSseFeed(&a, "data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"half, with \\\"error\\\": {\\\"message\\\": 1} in it\"}}]}"));
	ck(!a.error, "a reply that writes of an error is none");
	free(hkSseFeed(&a, "data: {\"error\":{\"code\":502,\"message\":\"Provider disconnected\"},\"choices\":[]}"));
	body = hkSseFinish(&a);
	ck(body && strstr(body, "half, with") && a.error, "words that came before it are kept, and why they end is known");
	free(body); hkSseFree(&a);
}

/* An SSE line longer than the read buffer used to arrive in pieces: the
   first piece was truncated JSON and every continuation failed the `data: `
   test and was discarded. Silent text loss. */
static void sse_longline_tests(void) {
	char path[] = "/tmp/hakolineXXXXXX";
	int fd = mkstemp(path);
	ck(fd >= 0, "temp file for the long-line test");
	if (fd < 0) return;
	FILE *w = fdopen(fd, "w");
	size_t big = 20000;
	fputs("data: {\"text\":\"", w);
	for (size_t i = 0; i < big; i++) fputc('x', w);
	fputs("\"}\n", w);
	fputs("short line\n", w);
	fclose(w);

	hkHttpNative h;
	memset(&h, 0, sizeof h);
	h.fp = fopen(path, "r");
	ck(h.fp != NULL, "reopened the long-line fixture");
	if (h.fp) {
		char buf[8192], *heap = NULL;
		char *l1 = hkHttpReadLine(&h, buf, sizeof buf, &heap);
		ck(l1 && strlen(l1) > big, "an oversized SSE line is reassembled whole");
		ck(l1 && strncmp(l1, "data: ", 6) == 0, "the reassembled line keeps its data: prefix");
		free(heap); heap = NULL;
		char *l2 = hkHttpReadLine(&h, buf, sizeof buf, &heap);
		ck(l2 && strncmp(l2, "short line", 10) == 0, "the NEXT line is not swallowed by the reassembly");
		ck(heap == NULL, "a short line allocates nothing");
		free(heap);
		fclose(h.fp);
	}
	unlink(path);
}

/* The paren dialect double-escaped: content="a\\nb" means a NEWLINE, and
   emitting \\\\n put a literal backslash-n into every file written that way. */
static void paren_escape_tests(void) {
	char name[80];
	char *j = hkParenArgsToJson("write_file(path=\"a.md\", content=\"one\\ntwo\\n\\nthree\")",
	                            name, sizeof name);
	ck(j != NULL, "paren dialect parses");
	if (j) {
		char *c = hkJsonFirst(j, "content", NULL);
		char *u = c ? hkJsonUnescape(c, (int)strlen(c)) : NULL;
		ck(u && !strcmp(u, "one\ntwo\n\nthree"), "paren \\n becomes a real newline, not literal n");
		free(c); free(u); free(j);
	}
	/* a lone backslash is still escaped so the JSON stays valid */
	j = hkParenArgsToJson("write_file(path=\"b\", content=\"C:\\\\x\")", name, sizeof name);
	if (j) {
		char *c = hkJsonFirst(j, "content", NULL);
		char *u = c ? hkJsonUnescape(c, (int)strlen(c)) : NULL;
		ck(u && strchr(u, '\\') != NULL, "a real backslash survives the round trip");
		free(c); free(u); free(j);
	}
}

/* A JSON string value ending in a backslash. The old lookbehind scan could not
   tell \" from \\" and ran off the end, returning NULL — and in the SSE loop a
   NULL dropped the ENTIRE delta, so a backslash landing on a delta boundary
   silently deleted that chunk of the answer. That is how a model's \n reached
   a file as a bare n. */
static void json_escape_scan_tests(void) {
	char *r = hkExtractJsonString("{\"text\":\"chat\\\\\"}", "text");
	ck(r != NULL, "a value ending in a backslash still parses");
	ck(r && !strcmp(r, "chat\\\\"), "the trailing escaped backslash is kept");
	free(r);

	r = hkExtractJsonString("{\"text\":\"say \\\"hi\\\"\"}", "text");
	ck(r && !strcmp(r, "say \\\"hi\\\""), "an escaped quote does not end the string");
	free(r);

	/* the two halves of a split delta must rejoin into one escape */
	char *a = hkExtractJsonString("{\"text\":\"chat\\\\\"}", "text");
	char *b = hkExtractJsonString("{\"text\":\"nA dog\"}", "text");
	char *ua = a ? hkJsonUnescape(a, (int)strlen(a)) : NULL;
	char *ub = b ? hkJsonUnescape(b, (int)strlen(b)) : NULL;
	char joined[64]; snprintf(joined, sizeof joined, "%s%s", ua?ua:"", ub?ub:"");
	ck(!strcmp(joined, "chat\\nA dog"), "a backslash split across deltas rejoins as one escape");
	free(a); free(b); free(ua); free(ub);
}

/* The claim must NEVER be skipped on the strength of cl_composing. The reader
   clears that flag while it parks and sets it again after; a tool call landing
   in the gap used to skip the claim and read the tty while the reader was also
   reading it — the freeze after a successful edit, and the "denied" nobody
   pressed. (Pre-acking so the wait returns at once; this asserts the invariant,
   not the timing.) */
static void stdin_claim_tests(void) {
	int saved = cl_composing;
	cl_composing = 0;
	hk_stdin_free = 1;
	hk_need_stdin = 0;
	hkClaimStdin();
	ck(hk_need_stdin == 1, "the keyboard claim is raised even when cl_composing is false");
	hkReleaseStdin();
	ck(hk_need_stdin == 0, "releasing the keyboard lowers the claim");
	cl_composing = saved;
}

/* Truncation must never be silent: the model that cannot see the end of a file
   will happily rewrite it from what it did see, and that destroys the tail. */
/* --- the <invoke>/<parameter> dialect built its arguments in a fixed 8 KB
   buffer: a large write_file landed CUT SHORT with no error, and a long
   parameter name wrote past the end of the stack buffer. --- */
static void invoke_dialect_tests(void) {
	char tmpl[] = "/tmp/hakoinvXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL invoke mkdtemp\n"); fails++; return; }
	char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof cwd)) return;
	if (chdir(dir) != 0) return;
	hkGrantProjectTrust();
	int saved_auto = E.ai_auto_approve; E.ai_auto_approve = 1;
	aiData dd; clInitAI(&dd); aiData *d = &dd;

	size_t body_n = 20000;
	char *body = malloc(body_n + 1);
	for (size_t i = 0; i < body_n; i++) body[i] = "ab\"\\\ncd\t"[i % 8];
	body[body_n] = '\0';
	size_t cap = body_n + 256;
	char *msg = malloc(cap);
	snprintf(msg, cap, "<invoke name=\"write_file\"><parameter name=\"path\">big.txt</parameter>"
	                   "<parameter name=\"content\">%s</parameter></invoke>", body);
	char **seen = NULL; int sn = 0, sc = 0, dups = 0;
	int n = hkReactToolExecAll(d, msg, &seen, &sn, &sc, &dups, NULL);
	ck(n == 1, "an <invoke> write_file runs");
	char *got = hkReadFileAll("big.txt", 1 << 20);
	ck(got && strlen(got) == body_n && !memcmp(got, body, body_n),
	   "a 20 KB write through <invoke> lands whole, quotes/backslashes/tabs intact");
	free(got);

	char *longname = malloc(12000 + 256);
	int o = snprintf(longname, 64, "<invoke name=\"read_file\"><parameter name=\"");
	memset(longname + o, 'k', 11000); o += 11000;
	snprintf(longname + o, 64, "\">x</parameter></invoke>");
	(void)hkReactToolExecAll(d, longname, &seen, &sn, &sc, &dups, NULL);
	ck(1, "an 11 KB parameter name does not overrun");

	/* the escaped value can be six times its source; the old buffer was 2x */
	char ctl[600]; int co = snprintf(ctl, 64, "<parameter name=\"content\">");
	memset(ctl + co, 1, 400); co += 400; snprintf(ctl + co, 64, "</parameter>");
	/* an unterminated parameter after a valid one looped forever once */
	char *hz = hkNormalizeToolDialect("x</invoke><parameter name=\"k\">v</parameter><parameter name=\"");
	ck(hz != NULL, "an unterminated <parameter> after a valid one terminates");
	free(hz);
	char *nz = hkNormalizeToolDialect(ctl);
	ck(nz && strstr(nz, "\\u0001") != NULL, "control bytes in a parameter are escaped, not overrun");
	free(nz);
	free(longname);

	for (int i = 0; i < sn; i++) free(seen[i]);
	free(seen);
	free(body); free(msg);
	E.ai_auto_approve = saved_auto;
	if (chdir(cwd) != 0) { /* nothing useful to do */ }
}

/* --- Qwen3-Coder / Qwen3.5 calls are XML, a parameter per element
   (<tool_call><function=NAME><parameter=KEY>value</parameter>...). The
   engine's next models write them; hako read them as prose and ran nothing. --- */
static void qwen_xml_tests(void) {
	char tmpl[] = "/tmp/hakoqwenXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL qwen mkdtemp\n"); fails++; return; }
	char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof cwd)) return;
	if (chdir(dir) != 0) return;
	hkGrantProjectTrust();
	int saved_auto = E.ai_auto_approve; E.ai_auto_approve = 1;
	aiData dd; clInitAI(&dd); aiData *d = &dd;
	char **seen = NULL; int sn = 0, sc = 0, dups = 0;

	char *r = hkNormalizeToolDialect("I'll write it.\n<tool_call>\n<function=write_file>\n<parameter=path>\npong.py\n</parameter>\n"
	                                 "<parameter=content>\nprint(\"hi\")\n</parameter>\n</function>\n</tool_call>");
	ck(r && strstr(r, "<tool name=\"write_file\">{\"path\": \"pong.py\", \"content\": \"print(\\\"hi\\\")\"}</tool>"),
	   "a Qwen XML call becomes a hako call, its value's own newlines dropped");
	ck(r && !strstr(r, "tool_call>") && !strncmp(r, "I'll write it.", 14), "its <tool_call> wrap goes, the prose before it stays");
	free(r);

	/* through the parser for real: quotes, backslashes, tabs, a blank line and an indent land as written */
	const char *code = "def f():\n\tif a == \"b\\n\":\n\n        return 'c'";
	char msg[1024];
	snprintf(msg, sizeof msg, "<tool_call>\n<function=write_file>\n<parameter=path>\nq.py\n</parameter>\n<parameter=content>\n%s\n"
	                          "</parameter>\n</function>\n</tool_call>", code);
	int n = hkReactToolExecAll(d, msg, &seen, &sn, &sc, &dups, NULL);
	ck(n == 1, "a Qwen XML write_file runs");
	char *got = hkReadFileAll("q.py", 1 << 16);
	ck(got && !strcmp(got, code), "its content lands byte for byte");
	free(got);

	/* two calls in one reply, and a call with no parameters */
	n = hkReactToolExecAll(d, "<tool_call>\n<function=write_file>\n<parameter=path>\nx.txt\n</parameter>\n<parameter=content>\none\n</parameter>\n"
	                          "</function>\n</tool_call>\n<tool_call>\n<function=write_file>\n<parameter=path>\ny.txt\n</parameter>\n"
	                          "<parameter=content>\ntwo\n</parameter>\n</function>\n</tool_call>", &seen, &sn, &sc, &dups, NULL);
	ck(n == 2, "two Qwen XML calls in one reply both run");
	r = hkNormalizeToolDialect("<tool_call>\n<function=list_dir>\n</function>\n</tool_call>");
	ck(r && strstr(r, "<tool name=\"list_dir\">{}</tool>"), "a call with no parameters gets empty arguments");
	free(r);

	/* the model drops a </parameter>, and the reply stops before </function> (a stop sequence) */
	n = hkReactToolExecAll(d, "<tool_call>\n<function=write_file>\n<parameter=path>\nz.txt\n<parameter=content>\nhello\n",
	                       &seen, &sn, &sc, &dups, NULL);
	got = hkReadFileAll("z.txt", 1 << 16);
	ck(n == 1 && got && !strcmp(got, "hello"), "a dropped </parameter> and a missing </function> still make the call");
	free(got);

	/* prose that only mentions the format is left alone, and a JSON <tool_call> still reads as before */
	r = hkNormalizeToolDialect("calls look like <function=a b> in that format");
	ck(!r || !strstr(r, "<tool name="), "a <function= that is not a name stays text");
	free(r);
	r = hkNormalizeToolDialect("as in <function=a b>:\n<tool_call>\n{\"name\": \"read_file\"}\n</tool_call>");
	ck(r && strstr(r, "<tool_call>\n{\"name\": \"read_file\"}"), "a JSON <tool_call> next to it keeps its wrap");
	free(r);

	for (int i = 0; i < sn; i++) free(seen[i]);
	free(seen);
	E.ai_auto_approve = saved_auto;
	if (chdir(cwd) != 0) { /* nothing useful to do */ }
}

/* --- read_file ranges (C4, 12-20): a big file comes back as a window, a range as asked --- */
static void read_range_tests(void) {
	char tmpl[] = "/tmp/hakoreadXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL read mkdtemp\n"); fails++; return; }
	char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof cwd)) return;
	if (chdir(dir) != 0) return;
	hkGrantProjectTrust();
	int saved_auto = E.ai_auto_approve; E.ai_auto_approve = 1;
	FILE *f = fopen("ten.txt", "w");
	if (f) { for (int i = 1; i <= 10; i++) fprintf(f, "line %d\n", i); fclose(f); }
	f = fopen("big.txt", "w");                       /* 3000 lines of 60 bytes: 180 KB, past the cap */
	if (f) { for (int i = 1; i <= 3000; i++) fprintf(f, "%-58d|\n", i); fclose(f); }
	f = fopen("wide.txt", "w");                      /* one 150 KB line, with a two-byte character at the cut */
	if (f) { for (int i = 0; i < 19999; i++) fputc('x', f); fputs("\xc3\xa9", f);
	         for (int i = 0; i < 150000; i++) fputc('y', f); fclose(f); }

	hkRepeatReset();
	char *r = hkExecTool("read_file", "{\"path\":\"ten.txt\"}");
	ck(r && !strcmp(r, "line 1\nline 2\nline 3\nline 4\nline 5\nline 6\nline 7\nline 8\nline 9\nline 10\n"),
	   "a small file still comes back whole, with no note");
	free(r);
	r = hkExecTool("read_file", "{\"path\":\"ten.txt\",\"start\":3,\"end\":5}");
	ck(r && !strncmp(r, "line 3\nline 4\nline 5\n\n", 22), "start and end read those lines");
	ckstr(r, "[lines 3-5 of 10", "a range says where it sits");
	free(r);
	r = hkExecTool("read_file", "{\"path\":\"ten.txt\",\"offset\":9,\"limit\":5}");
	ck(r && !strncmp(r, "line 9\nline 10\n\n", 16), "offset and limit (Claude Code's names) read a range");
	ckstr(r, "[lines 9-10 of 10", "a range past the end stops at the last line");
	free(r);
	r = hkExecTool("read_file", "{\"path\":\"ten.txt\",\"start\":\"7\"}");
	ck(r && !strncmp(r, "line 7\nline 8\nline 9\nline 10\n", 29), "a quoted start, no end: from there on");
	free(r);
	r = hkExecTool("read_file", "{\"path\":\"ten.txt\",\"start\":40}");
	ckstr(r, "the file has 10 lines", "a start past the end says how long the file is");
	free(r);
	r = hkExecTool("read_file", "{\"path\":\"ten.txt\",\"start\":1,\"end\":10}");
	ck(r && !strstr(r, "[lines"), "a range that is the whole file has no note");
	free(r);

	r = hkExecTool("read_file", "{\"path\":\"big.txt\"}");
	ck(r && strlen(r) < 21000, "a big file comes back as a 20 KB window, not its first 100 KB");
	ck(r && !strncmp(r, "1 ", 2), "the window starts at the top");
	ckstr(r, "of 3000.", "the window gives the file's length in lines");
	ckstr(r, "Do NOT rewrite the whole file", "and says it is not the whole file");
	free(r);
	r = hkExecTool("read_file", "{\"path\":\"big.txt\",\"start\":2990,\"end\":2991}");
	ck(r && !strncmp(r, "2990 ", 5) && strstr(r, "\n2991 ") && strstr(r, "[lines 2990-2991 of 3000"),
	   "a range deep in a big file reads it, no shell needed");
	free(r);
	r = hkExecTool("read_file", "{\"path\":\"big.txt\",\"start\":1,\"end\":3000}");
	ck(r && strlen(r) < 101000 && strstr(r, "of 3000"), "an asked range stays under the 100 KB cap");
	free(r);
	r = hkExecTool("read_file", "{\"path\":\"wide.txt\"}");
	ck(r && strlen(r) < 21000 && strstr(r, "cut short"), "one line past the window is cut, and says so");
	ck(r && !strstr(r, "\xc3\n") && !strncmp(r + 19999, "\n", 1), "the cut does not split a character");
	free(r);

	r = hkExecTool("edit_lines", "{\"path\":\"ten.txt\",\"start\":\"2\",\"new\":\"two\"}");
	free(r);
	r = hkExecTool("read_file", "{\"path\":\"ten.txt\",\"start\":1,\"end\":3}");
	ck(r && !strncmp(r, "line 1\ntwo\nline 3\n", 18), "edit_lines still takes a quoted start");
	free(r);

	E.ai_auto_approve = saved_auto;
	if (chdir(cwd) != 0) { /* nothing useful to do */ }
	char cmd[PATH_MAX + 16];
	snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
	if (system(cmd)) { /* best effort */ }
}

/* --- Qwen3.5's own chat shape for a local engine that says tools=qwen-xml (engine 12-20) --- */
static void qwen35_frame_tests(void) {
	ck(hkHakmToolsOf("arch=qwen35 tools=qwen-xml\n") == 1, "--info tools=qwen-xml is read");
	ck(hkHakmToolsOf("tools=qwen-xml extra=1") == 1, "by key, with keys after it");
	ck(hkHakmToolsOf("arch=qwen3 tools=qwen-json\n") == 0, "qwen-json keeps the Qwen3 prompt");
	ck(hkHakmToolsOf("tools=qwen-xml2") == 0 && hkHakmToolsOf("xtools=qwen-xml") == 0, "only that key and value");
	ck(hkHakmToolsOf("") == 0 && hkHakmToolsOf(NULL) == 0, "an engine that says nothing (v0.0.13, v0.0.14) keeps it too");

	aiData dd; clInitAI(&dd); aiData *d = &dd;
	aiPushMessage(d, "user", "hi");
	aiPushMessage(d, "assistant", "hello");
	aiPushMessage(d, "user", "write pong");
	aiPushMessage(d, "assistant", "I'll write it.\n<tool name=\"write_file\">{\"path\": \"pong.py\", \"content\": \"print(1)\\n\", \"n\": 2}</tool>");
	aiPushMessage(d, "user", "<observation tool=\"write_file\">wrote 9 bytes</observation>");
	aiPushMessage(d, "assistant", "<tool name=\"read_file\">{\"path\": \"pong.py\"}</tool>");
	aiPushMessage(d, "user", "<observation tool=\"read_file\">print(1)</observation>");
	aiPushMessage(d, "user", "<observation tool=\"list_dir\">pong.py</observation>");
	aiPushMessage(d, "assistant", "<tool name=\"glob\">not json</tool>");
	size_t fl = 0;
	char *f = hkMithraeumFrame(d, "SYS", 100, 1, &fl);
	if (f) { char *z = realloc(f, fl + 1); if (z) { f = z; f[fl] = '\0'; } }   /* a frame is counted, not NUL-ended */
	ck(f && !strncmp(f, "9 100 ", 6), "results in a row go as one message (9 with the system, from 10)");
	ckstr(f, "assistant\n5\nhello", "a turn before the last request has no think block");
	ckstr(f, "assistant\n203\n<think>\n\n</think>\n\nI'll write it.\n\n<tool_call>\n<function=write_file>\n"
	         "<parameter=path>\npong.py\n</parameter>\n<parameter=content>\nprint(1)\n\n</parameter>\n"
	         "<parameter=n>\n2\n</parameter>\n</function>\n</tool_call>",
	      "a past call goes back as Qwen3.5 writes it: think block, words, \\n\\n, raw values, numbers as JSON");
	ckstr(f, "user\n46\n<tool_response>\nwrote 9 bytes\n</tool_response>", "a result goes back as <tool_response>");
	ckstr(f, "<tool_response>\nprint(1)\n</tool_response>\n<tool_response>\npong.py\n</tool_response>",
	      "two results in a row share one message, joined by a newline");
	ckstr(f, "<think>\n\n</think>\n\n<tool_call>\n<function=read_file>\n", "a call with no words opens right after the think block");
	ckstr(f, "<think>\n\n</think>\n\n<tool name=\"glob\">not json</tool>", "a call that will not map stays as hako wrote it");
	cknot(f, "<observation", "no observation tag reaches it");
	free(f);
	f = hkMithraeumFrame(d, "SYS", 100, 0, &fl);
	if (f) { char *z = realloc(f, fl + 1); if (z) { f = z; f[fl] = '\0'; } }
	ck(f && !strncmp(f, "10 100 ", 7) && strstr(f, "<observation tool=\"list_dir\">") && !strstr(f, "<think>"),
	   "any other engine gets the history as it was");
	free(f);
	aiFreeMessages(d);
}

/* --- run_shell past its room keeps the start and the end (C4, 12-21) --- */
static void shell_cut_tests(void) {
	char tmpl[] = "/tmp/hakoshellXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL shell mkdtemp\n"); fails++; return; }
	char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof cwd)) return;
	if (chdir(dir) != 0) return;
	hkGrantProjectTrust();
	int saved_auto = E.ai_auto_approve; E.ai_auto_approve = 1;
	hkRepeatReset();
	char *r = hkExecTool("run_shell", "{\"cmd\":\"seq 1 30000\"}");   /* 168,894 bytes */
	ck(r && !strncmp(r, "1\n2\n3\n", 6), "a long output keeps its start");
	ck(r && strstr(r, "\n29999\n30000\n") && strlen(r) - (size_t)(strstr(r, "30000\n") - r) == 6, "and its end, the last line last");
	ckstr(r, "bytes cut from the middle", "and says the middle went");
	ck(r && strlen(r) < 30300, "inside run_shell's 30 KB room");
	ck(r && !strstr(r, "\n9999\n"), "the middle is gone");
	free(r);
	r = hkExecTool("run_shell", "{\"cmd\":\"printf 'hi\\\\n'\"}");
	ck(r && !strcmp(r, "hi\n"), "a short output comes back as it was");
	free(r);
	r = hkRunShellCapture("seq 1 100", 30, 10);                    /* 292 bytes into 30: smaller than one read */
	ck(r && !strncmp(r, "1\n2\n", 4) && strstr(r, "\n100\n"), "a room smaller than one read still keeps both ends");
	free(r);
	E.ai_auto_approve = saved_auto;
	if (chdir(cwd) != 0) { /* nothing useful to do */ }
	char cmd[PATH_MAX + 16];
	snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
	if (system(cmd)) { /* best effort */ }
}

/* --- the cost counts Claude's cache at its own prices, on either wire (C2, 12-21) --- */
static void cost_tests(void) {
	char *saved_model = E.ai_model, *saved_oauth = E.ai_oauth_provider;
	enum aiProviderType saved_type = E.ai_provider_type;
	E.ai_oauth_provider = NULL;
	E.ai_provider_type = AI_PROVIDER_OPENAI;
	E.ai_model = "claude-opus-5-5";                               /* $4 in, $20 out, a million */
	aiData d1; clInitAI(&d1);
	hkUpdateUsage(&d1, "{\"usage\":{\"input_tokens\":1000,\"cache_creation_input_tokens\":2000,"
	                   "\"cache_read_input_tokens\":10000,\"output_tokens\":500}}");
	double c = hkSessionCostUSD(&d1);
	ck(c > 0.02599 && c < 0.02601, "Anthropic's wire: a cache write at 1.25 and a read at 0.05, on top of input");
	aiData d2; clInitAI(&d2);
	hkUpdateUsage(&d2, "{\"usage\":{\"prompt_tokens\":13000,\"completion_tokens\":500,"
	                   "\"prompt_tokens_details\":{\"cached_tokens\":10000,\"cache_write_tokens\":2000}}}");
	c = hkSessionCostUSD(&d2);
	ck(c > 0.02599 && c < 0.02601, "a router's wire, the cached part inside prompt_tokens: the same call, the same price");
	ck(d1.total_in_tokens == 13000 && d2.total_in_tokens == 13000, "and the same count: all that went up, the cached part too");
	/* what a million tokens read back cost, by model, and a router's way to spell one (12-26) */
	static const struct { const char *model; double back; } RD[] = {
		{ "claude-opus-5-6", 0.20 }, { "anthropic/claude-sonnet-5.6", 0.10 }, { "claude-sonnet-5", 0.20 }, { "claude-opus-4-8", 0.50 },
		{ "claude-fable-5-2", 0.20 }, { "anthropic/claude-fable-5.1", 0.25 }, { "claude-fable-5", 1.0 }, { "claude-haiku-4-5", 0.10 },
	};
	for (size_t i = 0; i < sizeof RD / sizeof *RD; i++) {
		E.ai_model = (char *)RD[i].model;
		aiData r; clInitAI(&r);
		hkUpdateUsage(&r, "{\"usage\":{\"input_tokens\":0,\"cache_creation_input_tokens\":0,\"cache_read_input_tokens\":1000000,\"output_tokens\":1}}");
		c = hkSessionCostUSD(&r);
		if (c < RD[i].back || c > RD[i].back + 0.0001) { printf("FAIL a cache read with %s (got %.4f want %.4f)\n", RD[i].model, c, RD[i].back); fails++; }
	}
	E.ai_model = "anthropic/claude-haiku-5.5";                    /* $0.10 in and $0.50 out, up to a prompt of 100,000 */
	aiData h; clInitAI(&h);
	hkUpdateUsage(&h, "{\"usage\":{\"prompt_tokens\":100000,\"completion_tokens\":1000}}");
	c = hkSessionCostUSD(&h);
	ck(c > 0.01049 && c < 0.01051, "Haiku 5.5 through a router: its own price, not another Claude's");
	hkUpdateUsage(&h, "{\"usage\":{\"prompt_tokens\":200000,\"completion_tokens\":1000,\"prompt_tokens_details\":{\"cached_tokens\":150000}}}");
	c = hkSessionCostUSD(&h) - c;
	ck(c > 0.03499 && c < 0.03501, "past 100,000 five times as much, the cached part counted in");
	E.ai_model = "gpt-4o";                                        /* $2.50 in */
	aiData d3; clInitAI(&d3);
	hkUpdateUsage(&d3, "{\"usage\":{\"prompt_tokens\":10000,\"completion_tokens\":0,"
	                   "\"prompt_tokens_details\":{\"cached_tokens\":8000}}}");
	c = hkSessionCostUSD(&d3);
	ck(c > 0.01499 && c < 0.01501, "other models: what they read back at its own price, not the full one");
	E.ai_model = saved_model; E.ai_oauth_provider = saved_oauth; E.ai_provider_type = saved_type;
}

/* --- the bar: counts the eye takes in, and how full the window is (E, 12-21) --- */
static void bar_meter_tests(void) {
	char b[24];
	hkFmtCount(b, sizeof b, 950);      ck(!strcmp(b, "950"), "a count under a thousand stays whole");
	hkFmtCount(b, sizeof b, 9500);     ck(!strcmp(b, "9.5k"), "thousands with one decimal");
	hkFmtCount(b, sizeof b, 95000);    ck(!strcmp(b, "95k"), "tens of thousands without");
	hkFmtCount(b, sizeof b, 1234567);  ck(!strcmp(b, "1.2M"), "millions with one decimal");
	hkFmtCount(b, sizeof b, 12345678); ck(!strcmp(b, "12M"), "tens of millions without");
	enum aiProviderType saved_type = E.ai_provider_type;
	E.ai_provider_type = AI_PROVIDER_MITHRAEUM;                  /* an 8192 window here */
	aiData d; clInitAI(&d);
	char *sys = malloc(8001);
	if (sys) { memset(sys, 'w', 8000); sys[8000] = '\0'; }
	d.system_prompt = sys;
	aiPushMessage(&d, "user", "hello");
	hkShouldFold(&d);
	ck(d.ctx_pct > 0 && d.ctx_pct == hkContextPercent(&d), "the fold check, before every request, keeps the bar's meter");
	d.system_prompt = NULL; free(sys);
	aiFreeMessages(&d);
	E.ai_provider_type = saved_type;
}

/* --- the "worked for" line says what the turn used (C2, 12-21) --- */
/* The bar's climb once the window changed width since it was drawn: every bar row ends
   in \n, so a reflowing terminal re-wraps each on its own. "Everything wrapped once",
   twice the bar's height, climbed up to ten rows past it and erased the chat (12-21) */
/* ctrl+o as a reply prints: the bar came back between the two, and the render took it down in its file only (12-30) */
static void capture_bar_tests(void) {
	aiData d; memset(&d, 0, sizeof d); pthread_mutex_init(&d.lock, NULL);
	d.history = calloc(AI_HISTORY_MAX, sizeof(char *)); d.history_role = calloc(AI_HISTORY_MAX, 1);
	aiPushHistoryStore(&d, "what was said", HK_ROLE_USER);
	int h = cl_bar_h, f = cl_bar_field, c = cl_bar_cols, rows = 0; clStreamLine *at = cl_stream_at;
	clStreamLine half; memset(&half, 0, sizeof half); strcpy(half.buf, "half a line"); half.len = half.echoed = 11; half.shown = 13;
	cl_bar_h = 5; cl_bar_field = 2; cl_bar_cols = 100; cl_stream_at = &half;
	char *b = clCaptureRange(&d, 0, d.history_count, 1, HK_ROLE_SYSTEM, &rows);
	ckstr(b, "what was said", "the transcript has the chat");
	cknot(b, "\x1b[J", "and nothing that takes the bar down");
	cknot(b, "half a line", "nor the line being written");
	ck(cl_bar_h == 5 && cl_bar_field == 2, "the bar on the screen is still known to be there");
	ck(half.shown == 13 && cl_out_depth == 0, "and so is the line over it");
	free(b); cl_bar_h = h; cl_bar_field = f; cl_bar_cols = c; cl_stream_at = at;
	aiClearHistory(&d); free(d.history); free(d.history_role); pthread_mutex_destroy(&d.lock);
}

static void bar_climb_tests(void) {
	int keep_composing = cl_composing, keep_len = cl_line_len, keep_cur = cl_line_cur;
	const char *keep_buf = cl_line_buf, *keep_prompt = cl_line_prompt;
	static char line[160];
	memset(line, 'x', 150); line[150] = '\0';
	/* drawn 100 wide: the blank row, the top rule, the field, the bottom rule, the hint */
#define BAR_AT(w) (cl_bar_h = 5, cl_bar_field = 2, cl_bar_cols = 100, cl_redraw_oldrpos = 0, cl_cols_pinned = (w))
	cl_composing = 0;
	BAR_AT(100); ck(clBarUpToTop() == 2, "bar: at the width it was drawn, its top is two rows over the field");
	BAR_AT(120); ck(clBarUpToTop() == 2, "bar: widened, nothing wraps: still two");
	BAR_AT(90);  ck(clBarUpToTop() == 3, "bar: narrowed to 90, the 99-cell rule takes two rows, the empty one still one");
	BAR_AT(40);  ck(clBarUpToTop() == 4, "bar: narrowed to 40, the rule takes three");
	cl_composing = 1; cl_line_prompt = "> "; cl_line_buf = line; cl_line_len = 150; cl_line_cur = 150;
	BAR_AT(120); ck(clBarUpToTop() == 3, "bar: a typed line is one soft-wrapped line: 152 cells at 120 wide put the cursor a row down");
	/* at the prompt, no turn running, the same: it was not counted there, and a long message left
	   the bar's top rule behind when it was sent, at the turn's end and at a question (12-25) */
	cl_composing = 0;
	BAR_AT(120); ck(clBarUpToTop() == 3, "bar: and the same with no turn running");
	BAR_AT(100); cl_redraw_oldrpos = 1; ck(clBarUpToTop() == 3, "bar: so does a cursor on the line's second row, the width unchanged");
	cl_line_buf = NULL;
	BAR_AT(120);
	{
		FILE *cap = tmpfile();
		int out = dup(STDOUT_FILENO);
		fflush(stdout);
		dup2(fileno(cap), STDOUT_FILENO);
		clBarHideRaw();
		fflush(stdout);
		dup2(out, STDOUT_FILENO);
		close(out);
		char got[64] = "";
		rewind(cap);
		size_t gn = fread(got, 1, sizeof got - 1, cap);
		got[gn] = '\0';
		fclose(cap);
		ck(!strcmp(got, "\r\x1b[2A\x1b[J"), "bar: taken down after a widening, it climbs its two rows, not twelve into the chat");
		ck(cl_bar_h == 0 && cl_bar_cols == 0, "bar: and is gone");
	}
#undef BAR_AT
	cl_cols_pinned = 0;
	cl_composing = keep_composing; cl_line_buf = keep_buf; cl_line_prompt = keep_prompt;
	cl_line_len = keep_len; cl_line_cur = keep_cur;
}

static void turn_usage_tests(void) {
	char *saved_model = E.ai_model, *saved_oauth = E.ai_oauth_provider;
	enum aiProviderType saved_type = E.ai_provider_type;
	E.ai_oauth_provider = NULL; E.ai_provider_type = AI_PROVIDER_OPENAI;
	E.ai_model = "gpt-4o";                                        /* $2.50 in, $10 out, a million */
	aiData d; clInitAI(&d);
	char u[128];
	hkUpdateUsage(&d, "{\"usage\":{\"prompt_tokens\":5000,\"completion_tokens\":100}}");   /* an earlier turn */
	d.turn_in0 = d.total_in_tokens; d.turn_out0 = d.total_out_tokens; d.turn_calls0 = d.calls; d.turn_cost0 = d.cost_usd;
	hkTurnUsage(u, sizeof u, &d);
	ck(!u[0], "a turn that has not called the model yet says nothing");
	hkUpdateUsage(&d, "{\"usage\":{\"prompt_tokens\":20000,\"completion_tokens\":500}}");
	hkUpdateUsage(&d, "{\"usage\":{\"prompt_tokens\":28000,\"completion_tokens\":700}}");
	hkTurnUsage(u, sizeof u, &d);
	ck(!strcmp(u, " \xC2\xB7 2 calls \xC2\xB7 \xE2\x86\x91" "48k \xE2\x86\x93" "1.2k \xC2\xB7 $0.13"), "its own calls, tokens and price, not the earlier turn's");
	d.turn_in0 = d.total_in_tokens; d.turn_out0 = d.total_out_tokens; d.turn_calls0 = d.calls; d.turn_cost0 = d.cost_usd;
	hkUpdateUsage(&d, "{\"usage\":{\"prompt_tokens\":3000,\"completion_tokens\":50}}");
	hkTurnUsage(u, sizeof u, &d);
	ck(!strcmp(u, " \xC2\xB7 \xE2\x86\x91" "3.0k \xE2\x86\x93" "50 \xC2\xB7 $0.008"), "one call is not counted out loud; under a cent shows three places");
	d.call_in_est = 12000;                                   /* the next call, on its way */
	hkTurnUsage(u, sizeof u, &d);
	ck(!strcmp(u, " \xC2\xB7 2 calls \xC2\xB7 \xE2\x86\x91~15k \xE2\x86\x93" "50 \xC2\xB7 $0.008"), "a call on its way counts at once, its size marked as a guess");
	hkUpdateUsage(&d, "{\"usage\":{\"prompt_tokens\":11000,\"completion_tokens\":30}}");
	hkTurnUsage(u, sizeof u, &d);
	ck(d.call_in_est == 0 && !strcmp(u, " \xC2\xB7 2 calls \xC2\xB7 \xE2\x86\x91" "14k \xE2\x86\x93" "80 \xC2\xB7 $0.04"), "and its real count takes the guess's place when the reply lands");
	E.ai_oauth_provider = "github-copilot";
	hkTurnUsage(u, sizeof u, &d);
	ck(!strcmp(u, " \xC2\xB7 2 calls \xC2\xB7 \xE2\x86\x91" "14k \xE2\x86\x93" "80"), "a plan's flat rate has no price");
	d.turn_in0 = d.total_in_tokens; d.turn_out0 = d.total_out_tokens; d.turn_calls0 = d.calls; d.turn_cost0 = d.cost_usd;
	d.call_in_est = 2100;
	hkTurnUsage(u, sizeof u, &d);
	ck(!strcmp(u, " \xC2\xB7 \xE2\x86\x91~2.1k \xE2\x86\x93" "0"), "a turn's first call shows the moment it goes out");
	d.call_in_est = 0;
	E.ai_oauth_provider = NULL; E.ai_provider_type = AI_PROVIDER_ANTHROPIC; E.ai_model = "claude-sonnet-4-5";
	d.turn_in0 = d.total_in_tokens; d.turn_out0 = d.total_out_tokens; d.turn_calls0 = d.calls; d.turn_cost0 = d.cost_usd;
	hkUpdateUsage(&d, "{\"usage\":{\"input_tokens\":1000,\"cache_creation_input_tokens\":0,\"cache_read_input_tokens\":40000,\"output_tokens\":200}}");
	hkTurnUsage(u, sizeof u, &d);
	ck(strstr(u, "\xE2\x86\x91" "41k \xE2\x86\x93" "200") != NULL, "Claude's own wire: what went up counts the cached part");
	E.ai_provider_type = AI_PROVIDER_OPENAI;
	d.turn_in0 = d.total_in_tokens; d.turn_out0 = d.total_out_tokens; d.turn_calls0 = d.calls; d.turn_cost0 = d.cost_usd;
	hkUpdateUsage(&d, "{\"usage\":{\"prompt_tokens\":41000,\"completion_tokens\":200,\"prompt_tokens_details\":{\"cached_tokens\":40000}}}");
	hkTurnUsage(u, sizeof u, &d);
	ck(strstr(u, "\xE2\x86\x91" "41k \xE2\x86\x93" "200") != NULL, "a router's count, which holds it already, is not counted twice");
	/* 12-21: a reply hako hung up on at its tool call (ChatGPT's text dialect: that API
	   takes no stop sequence, and its count comes after the call) went uncounted */
	E.ai_oauth_provider = "chatgpt"; E.ai_model = "gpt-5.5";
	d.turn_in0 = d.total_in_tokens; d.turn_out0 = d.total_out_tokens; d.turn_calls0 = d.calls; d.turn_cost0 = d.cost_usd; d.turn_est0 = d.est_calls;
	d.call_in_est = 4000; d.call_out_est = 60;
	hkUpdateUsage(&d, "data: {\"type\":\"response.output_text.delta\",\"delta\":\"</tool>\"}");
	hkTurnUsage(u, sizeof u, &d);
	ck(!strcmp(u, " \xC2\xB7 \xE2\x86\x91~4.0k \xE2\x86\x93~60"), "a call hung up on before its count goes in at its estimated size, marked ~");
	d.call_in_est = 3900;
	hkUpdateUsage(&d, "{\"response\":{\"usage\":{\"input_tokens\":4100,\"output_tokens\":20}}}");
	hkTurnUsage(u, sizeof u, &d);
	ck(!strcmp(u, " \xC2\xB7 2 calls \xC2\xB7 \xE2\x86\x91~8.1k \xE2\x86\x93~80"), "the next call's real count adds to it, the turn still marked ~");
	d.turn_in0 = d.total_in_tokens; d.turn_out0 = d.total_out_tokens; d.turn_calls0 = d.calls; d.turn_cost0 = d.cost_usd; d.turn_est0 = d.est_calls;
	d.call_in_est = 500;
	hkUpdateUsage(&d, "data: {\"type\":\"response.output_text.delta\",\"delta\":\"hi\"}");
	hkTurnUsage(u, sizeof u, &d);
	ck(!u[0] && d.call_in_est == 0, "a reply that says no count and was not hung up on counts nothing, as before");
	aiFreeMessages(&d);
	E.ai_model = saved_model; E.ai_oauth_provider = saved_oauth; E.ai_provider_type = saved_type;
}

/* --- a read that went stale leaves the chat at the next turn (C4, 12-21) --- */
static int stale_has(int i, const char *s) {
	return i < G_AI.message_count && G_AI.messages[i].content && strstr(G_AI.messages[i].content, s) != NULL;
}
static void stale_read_tests(void) {
	char tmpl[] = "/tmp/hakostaleXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL stale mkdtemp\n"); fails++; return; }
	char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof cwd)) return;
	if (chdir(dir) != 0) return;
	hkGrantProjectTrust();
	int saved_auto = E.ai_auto_approve; E.ai_auto_approve = 1;
	enum aiProviderType saved_type = E.ai_provider_type;
	E.ai_provider_type = AI_PROVIDER_OPENAI;
	const char *names[4] = { "a.txt", "b.txt", "c.txt", "d.txt" };
	for (int k = 0; k < 4; k++) {                    /* 2 KB each, past the size worth a stub */
		FILE *f = fopen(names[k], "w");
		if (f) { for (int n = 0; n < 2000; n++) fputc('a' + k, f); fputc('\n', f); fclose(f); }
	}
	hkRepeatReset();
	aiFreeMessages(&G_AI);
	aiPushMessage(&G_AI, "user", "look at the files");
	static char obs[16000], esc[16000], body[16500];
	char *ra = hkExecTool("read_file", "{\"path\":\"a.txt\"}");              /* lands at 1 */
	snprintf(obs, sizeof obs, "<observation tool=\"read_file\">%s</observation>", ra ? ra : "");
	aiPushMessage(&G_AI, "user", obs);
	char *rb = hkExecTool("read", "{\"path\":\"b.txt\"}");                   /* 2, by an alias */
	snprintf(obs, sizeof obs, "<observation tool=\"read\">%s</observation>", rb ? rb : "");
	aiPushMessage(&G_AI, "user", obs);
	char *rc = hkExecTool("read_file", "{\"path\":\"c.txt\"}");              /* 3, a native tool message */
	hkJsonEscapeInto(rc ? rc : "", esc, (int)sizeof esc);
	snprintf(body, sizeof body, "\"tool_call_id\":\"call_1\",\"content\":\"%s\"", esc);
	aiPushMessageRaw(&G_AI, "tool", body, 2);
	char *w = hkExecTool("write_file", "{\"path\":\"a.txt\",\"content\":\"new\\n\"}");   /* 4: a.txt changed */
	aiPushMessage(&G_AI, "user", "<observation tool=\"write_file\">wrote</observation>");
	char *rc2 = hkExecTool("read_file", "{\"path\":\"c.txt\"}");             /* 5: c.txt read again */
	aiPushMessageRaw(&G_AI, "tool", body, 2);
	hkSlimOldReads(&G_AI);
	ck(stale_has(1, "<observation tool=\"read_file\">(an older read of a.txt, taken out") && !stale_has(1, "aaaa"),
	   "a read of a file written since gives way to a line saying so");
	ck(stale_has(2, "bbbb"), "a read nothing touched since stays");
	ck(stale_has(3, "\"tool_call_id\":\"call_1\",\"content\":\"(an older read of c.txt") && !stale_has(3, "cccc"),
	   "a native tool result read again later goes too, inside its JSON");
	ck(stale_has(5, "cccc"), "and the newer copy stays");
	char *w3 = hkExecTool("write_file", "{\"path\":\"b.txt\",\"content\":\"new\\n\"}");
	E.ai_provider_type = AI_PROVIDER_MITHRAEUM;
	hkSlimOldReads(&G_AI);
	ck(stale_has(2, "bbbb"), "a local engine keeps its chat as it was (it would read it all again)");
	E.ai_provider_type = AI_PROVIDER_OPENAI;
	char *rd = hkExecTool("read_file", "{\"path\":\"d.txt\"}");              /* 6 */
	snprintf(obs, sizeof obs, "<observation tool=\"read_file\">%s</observation>", rd ? rd : "");
	aiPushMessage(&G_AI, "user", obs);
	aiDropMessagesFrom(&G_AI, 6);                                             /* a rewind: places move */
	aiPushMessage(&G_AI, "user", obs);
	char *w2 = hkExecTool("write_file", "{\"path\":\"d.txt\",\"content\":\"new\\n\"}");
	hkSlimOldReads(&G_AI);
	ck(stale_has(6, "dddd"), "once the history was cut or rewritten, an older read is left where it is");
	free(ra); free(rb); free(rc); free(w); free(rc2); free(rd); free(w2); free(w3);
	aiFreeMessages(&G_AI);
	E.ai_provider_type = saved_type; E.ai_auto_approve = saved_auto;
	if (chdir(cwd) != 0) { /* nothing useful to do */ }
	char cmd[PATH_MAX + 16];
	snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
	if (system(cmd)) { /* best effort */ }
}

/* the few file commands a page and the phone app have for a shell (hkMiniShell, 12-25) */
static void phone_shell(const char *cmd, const char *want) {
	char *r = hkMiniShell(cmd), what[300];
	snprintf(what, sizeof what, "phone shell: %.200s", cmd);
	ckstr(r, want, what);
	free(r);
}
static void phone_shell_tests(void) {
#ifndef _WIN32
	char tmpl[] = "/tmp/hakophoneXXXXXX", cwd[PATH_MAX], cmd[256];
	char *dir = mkdtemp(tmpl);
	if (!dir || !getcwd(cwd, sizeof cwd)) { printf("FAIL phone shell mkdtemp\n"); fails++; return; }
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	setenv("HOME", dir, 1);
	snprintf(cmd, sizeof cmd, "mkdir -p %s/work && cd %s/work && echo milk > a.txt && printf k > keep.txt && printf 'P\\000NG' > pic.png", dir, dir);
	if (system(cmd)) {}
	snprintf(cmd, sizeof cmd, "%s/work", dir);
	if (chdir(cmd)) {}
	int was = E.ai_provider_type;
	E.ai_provider_type = AI_PROVIDER_MITHRAEUM;
	phone_shell("ls", "a.txt"); phone_shell("cat a.txt", "milk"); phone_shell("echo eggs >> a.txt", "added 5 bytes"); phone_shell("tail -1 a.txt", "eggs");
	phone_shell("cat a.txt | grep x", "a pipe"); phone_shell("rm *.txt", "a wildcard");
	phone_shell("mkdir -p sub/x && cp a.txt sub/x", "copied a.txt to sub/x/a.txt"); phone_shell("mv sub/x/a.txt 'my list.txt'", "moved");
	phone_shell("cat 'my list.txt'", "eggs"); phone_shell("cp a.txt 'my list.txt'", "already exists");
	phone_shell("rm 'my list.txt'", "kept in .hako/trash"); phone_shell("cat 'my list.txt'", "no such file");
	phone_shell("rm ../out.txt", "outside"); phone_shell("echo hi > ../../x", "outside"); phone_shell("cat /etc/passwd", "outside");
	/* a picture: not printed, and moved, copied and thrown away byte for byte */
	phone_shell("cat pic.png", "not a text file"); phone_shell("cp pic.png sub/", "copied pic.png to sub/pic.png"); phone_shell("mv sub/pic.png sub/b.png", "moved");
	long n = 0, m = 0;
	char *x = hk_fs_read("pic.png", 0, &n), *y = hk_fs_read("sub/b.png", 0, &m);
	ck(x && y && n == m && !memcmp(x, y, (size_t)n), "phone shell: a picture copied and moved is the same, byte for byte");
	free(x); free(y);
	phone_shell("rm pic.png", "kept in .hako");
	/* folders: moved as they are, thrown away only with -r, never the project or hako's own */
	phone_shell("rm sub", "is a folder"); phone_shell("cp sub other", "is a folder"); phone_shell("mv sub other", "moved sub to other"); phone_shell("ls other", "b.png");
	phone_shell("rm -r other", "kept in .hako/trash"); phone_shell("ls other", "no such file"); phone_shell("rm -rf .", "stays where it is"); phone_shell("rm -rf .hako", "stays where it is"); phone_shell("mv . x", "stays where it is");
	phone_shell("python3 x.py", "no programs"); phone_shell("echo $HOME", "$"); phone_shell("echo new > keep.txt", "already exists and nothing was written");
	phone_shell("echo 'a\nb' > n.txt; cat n.txt", "a\nb"); phone_shell("wc a.txt", "2 2 10"); phone_shell("cat nope && rm a.txt", "no such file"); phone_shell("cat a.txt", "milk");
	phone_shell("echo \"unclosed", "quote"); phone_shell("", "nothing to say");
	/* the endings a model puts on a command by habit: read as a file named 2, and as one outside the project */
	phone_shell("cat a.txt 2>/dev/null", "milk\neggs\n"); phone_shell("ls gone 2>&1", "gone: no such file"); phone_shell("touch t.txt > /dev/null 2>&1 && rm t.txt", "removed t.txt");
	phone_shell("cat a.txt >/dev/null", "nothing to say"); phone_shell("echo 2 >> a.txt && tail -1 a.txt", "2\n");
	/* a refusal says why, and nothing is lost */
	mkdir("shut", 0755); close(open("shut/in.txt", O_CREAT | O_WRONLY, 0644)); chmod("shut", 0555);
	if (geteuid() != 0) { phone_shell("mv shut/in.txt out.txt", "Permission denied"); phone_shell("ls shut", "in.txt"); phone_shell("touch shut/new.txt", "Permission denied"); }
	chmod("shut", 0755);
	E.ai_provider_type = was;
	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	if (chdir(cwd)) {}
	snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
	if (system(cmd)) {}
#endif
}

/* A resize, or the end of a turn, while a slow terminal takes what is drawn: the write was cut
   short, and the C library dropped the rest of its buffer (12-26) */
#ifndef _WIN32
static int slow_pipe[2];
static long slow_got;
static void slow_nudge(int sig) { (void)sig; }
static void *slow_reader(void *a) {
	char b[4096];
	ssize_t n;
	hkBlockWinch();
	for (int i = 0; i < 4; i++) { usleep(30000); pthread_kill(g_main_thread, SIGWINCH); }      /* the pipe is full by now */
	while ((n = read(slow_pipe[0], b, sizeof b)) > 0) {
		for (ssize_t i = 0; i < n; i++) slow_got += b[i] == 'x';
		if (slow_got < 100000) pthread_kill(g_main_thread, SIGUSR1);
	}
	return a;
}
#endif
static void slow_terminal_tests(void) {
#ifndef _WIN32
	struct sigaction sa, was_w, was_u;
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = slow_nudge;                      /* as clWinchInstall: a wait for a key must end */
	sigaction(SIGWINCH, &sa, &was_w);
	sigaction(SIGUSR1, &sa, &was_u);
	pthread_t t, was_main = g_main_thread;
	int was_set = g_main_thread_set, out = dup(STDOUT_FILENO);
	g_main_thread = pthread_self(); g_main_thread_set = 1;
	fflush(stdout);
	if (out < 0 || pipe(slow_pipe) != 0) { printf("FAIL slow terminal pipe\n"); fails++; return; }
	dup2(slow_pipe[1], STDOUT_FILENO);
	close(slow_pipe[1]);
	pthread_create(&t, NULL, slow_reader, NULL);
	clFrameBegin();
	for (int i = 0; i < 2000; i++) printf("%0100d%c", 0, i % 40 ? 'x' : '\n');
	for (int i = 0; i < 2000; i++) printf("%.*s", 100, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
	sigset_t in, wait, back, after;
	pthread_sigmask(SIG_BLOCK, NULL, &in);
	clFrameYield();
	pthread_sigmask(SIG_BLOCK, NULL, &wait);
	clFrameResume();
	pthread_sigmask(SIG_BLOCK, NULL, &back);
	clFrameEnd();
	pthread_sigmask(SIG_BLOCK, NULL, &after);
	fflush(stdout);
	dup2(out, STDOUT_FILENO);
	close(out);
	pthread_join(t, NULL);
	close(slow_pipe[0]);
	g_main_thread = was_main; g_main_thread_set = was_set;
	sigaction(SIGWINCH, &was_w, NULL);
	sigaction(SIGUSR1, &was_u, NULL);
	char what[160];
	snprintf(what, sizeof what, "slow terminal: a resize in the middle of drawing loses nothing (%ld of 201950 letters)", slow_got);
	ck(slow_got == 201950, what);
	ck(sigismember(&in, SIGWINCH) && sigismember(&in, SIGUSR1) && sigismember(&in, SIGUSR2) && sigismember(&back, SIGWINCH)
	   && !sigismember(&wait, SIGWINCH) && !sigismember(&wait, SIGUSR1) && !sigismember(&after, SIGWINCH) && !sigismember(&after, SIGUSR2),
	   "slow terminal: it is told of a resize while it waits for a key, and after");
#endif
}

static void creds_wipe(void);
/* 12-25: Nous was never asked how full its plan is, a Claude pass that had run out was asked with
   as it was, and in the app every turn began with no numbers at all. A pretend curl answers what
   the file named like the end of the address holds, and notes who was asked with which pass. */
static char limit_dir[64];
static void limit_reply(const char *name, const char *json) {
	char p[128];
	snprintf(p, sizeof p, "%s/%s", limit_dir, name);
	hk_fs_write(p, json, strlen(json), 0);
}
static char *limit_asked(void) {
	char p[128];
	snprintf(p, sizeof p, "%s/asked", limit_dir);
	char *s = hk_fs_read(p, 0, NULL);
	return s ? s : strdup("");
}
static int limit_pct(const char *name) {
	for (int i = 0; i < hk_lim_n; i++) if (!strcmp(hk_lim[i].name, name)) return hk_lim[i].pct;
	return -1;
}
static void limit_signin(const char *prov) {
	creds_wipe();
	hkApplyProviderAlias(prov);
	free(E.ai_oauth_provider); E.ai_oauth_provider = strdup(prov);
	free(E.ai_api_key); E.ai_api_key = strdup("FAKE-pass");
	char p[128];
	snprintf(p, sizeof p, "%s/.hako/cache/limits", limit_dir);
	unlink(p);
	hk_lim_who[0] = '\0'; hk_lim_n = 0;
}
static void limits_ask_tests(void) {
#ifndef _WIN32
	char tmpl[] = "/tmp/hakoaskXXXXXX", cmd[160];
	if (!mkdtemp(tmpl)) { printf("FAIL limits ask mkdtemp\n"); fails++; return; }
	snprintf(limit_dir, sizeof limit_dir, "%s", tmpl);
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL, *path = strdup(getenv("PATH") ? getenv("PATH") : "/usr/bin:/bin");
	char np[PATH_MAX];
	snprintf(np, sizeof np, "%s:%s", limit_dir, path);
	setenv("HOME", limit_dir, 1); setenv("PATH", np, 1);
	limit_reply("curl", "#!/bin/sh\nd=${0%/*}; u=; h=\n"
	            "while [ $# -gt 0 ]; do case $1 in https://*) u=$1;; -H) case $2 in @*) h=${2#@};; *) h2=$2;; esac;; esac; shift; done\n"
	            "echo \"$u $( (cat \"$h\"; echo \"$h2\") 2>/dev/null | grep -io 'FAKE-[a-z0-9-]*' | head -1)\" >> $d/asked\ncat \"$d/${u##*/}\" 2>/dev/null\n");
	snprintf(cmd, sizeof cmd, "chmod 755 %s/curl", limit_dir);
	if (system(cmd)) {}
	if (!G_AI.history) clInitAI(&G_AI);
	long now = hk_time_unix();
	char j[1600], *a, *b = NULL; size_t bl = 0, bc = 0;
	int m;

	limit_signin("nous");
	hkLimitsFromHeaders("x-ratelimit-limit-requests: 100\r\nx-ratelimit-remaining-requests: 100\r\nx-ratelimit-reset-requests: 3600s\r\n");
	ck(limit_pct("req") == 0 && !hk_lim_hdr, "limits: how many requests an hour is no plan, so the provider is still asked for it");
	snprintf(j, sizeof j, "{\"user\":{\"email\":\"FAKE@example.com\"},\"usage_window\":{\"gauges\":["
	         "{\"id\":\"day\",\"scope\":\"all\",\"label\":\"Today\",\"used_bp\":250,\"resets_at_ms\":%ld000},"
	         "{\"id\":\"month\",\"scope\":\"all\",\"label\":\"This month\",\"used_bp\":1420,\"resets_at_ms\":%ld000},"
	         "{\"id\":\"top_tier\",\"scope\":\"top_tier\",\"label\":\"Largest\",\"used_bp\":6000,\"resets_at_ms\":%ld000},"
	         "{\"id\":\"x\",\"scope\":\"team\",\"label\":\"Team\",\"used_bp\":9900,\"resets_at_ms\":0}]},"
	         "\"subscription\":{\"monthly_credits\":20,\"credits_remaining\":1},\"paid_service_access\":{\"purchased_credits_remaining\":4.5}}",
	         now + 3600, now + 90000, now + 90000);
	limit_reply("account", j);
	hkLimitsAsk(1);
	m = hkLimMain(); a = limit_asked();
	ck(strstr(a, "portal.nousresearch.com/api/oauth/account FAKE-pass") != NULL, "limits: Nous is asked, with its own sign-in");
	ck(limit_pct("day") == 3 && limit_pct("month") == 14 && limit_pct("largest models") == 60 && limit_pct("Team") < 0
	   && m >= 0 && !strcmp(hk_lim[m].name, "month") && hk_lim[m].reset == now + 90000,
	   "limits: Nous's day and month as it counts them, its fullest leads, not the one for some models nor one hako does not know");
	ck(!strcmp(hk_lim_note, "$4.50 in credits"), "limits: and the credits bought beside the plan");
	free(a);

	/* the app and the browser start hako anew for every turn */
	hk_lim_who[0] = '\0'; hk_lim_n = 0; hk_lim_asked = hk_lim_at = 0; hk_lim_note[0] = '\0';
	hkLimitsJson(&b, &bl, &bc);
	ck(b && strstr(b, "\"head\":\"month 14%\""), "limits: a hako started anew knows them at once");
	free(b); b = NULL; bl = bc = 0;
	hkLimitsAsk(0);
	a = limit_asked();
	ck(strstr(a, "account") && !strstr(strstr(a, "account") + 1, "account"), "limits: and does not ask again for ten minutes");
	free(a);
	limit_reply("account", "{\"error\":\"invalid_token\",\"message\":\"this pass may not read the account\"}");
	hk_lim_at -= 7500;
	hkLimitsAsk(1);
	int from = G_AI.history_count;
	hkLimitsSay(&G_AI);
	ck(hk_lim_n == 4 && G_AI.history_count == from + 6 && strstr(G_AI.history[from + 5], "from 2h 5m ago, not renewed: this pass may not read"),
	   "limits: refused a second time, the numbers from before stay and say how old they are");
	snprintf(j, sizeof j, "{\"usage_window\":{\"gauges\":[{\"id\":\"week\",\"scope\":\"all\",\"used_bp\":100,\"resets_at_ms\":0}]},\"subscription\":{},\"paid_service_access\":{}}");
	limit_reply("account", j);
	hkLimitsAsk(1);
	ck(limit_pct("week") == 1 && limit_pct("month") < 0 && limit_pct("largest models") < 0 && limit_pct("req") == 0 && !hk_lim_note[0],
	   "limits: a window the provider names no more is gone, and so are the credits");
	hkHandleSlash(&G_AI, ":logout");
	snprintf(j, sizeof j, "%s/.hako/cache/limits", limit_dir);
	ck(access(j, F_OK) != 0, "limits: signed out, they are gone from the disk too");

	limit_signin("nous");
	limit_reply("account", "{\"usage_window\":null,\"subscription\":{\"monthly_credits\":20,\"credits_remaining\":5,\"current_period_end\":\"2030-01-01T00:00:00Z\"}}");
	hkLimitsAsk(1);
	ck(hk_lim_n == 1 && limit_pct("month") == 75 && hk_lim[0].reset == 1893456000L, "limits: a Nous plan without windows shows its month of credits");

	limit_signin("nous");
	snprintf(j, sizeof j, "x-nous-credits-window-gauges: [{\"id\":\"day\",\"scope\":\"all\",\"label\":\"Today\",\"used_bp\":1250,\"resets_at_ms\":%ld000},"
	         "{\"id\":\"week\",\"scope\":\"all\",\"label\":\"This week\",\"used_bp\":4000,\"resets_at_ms\":%ld000}]\r\n"
	         "x-ratelimit-limit-requests: 100\r\nx-ratelimit-remaining-requests: 30\r\nx-ratelimit-reset-requests: 3600s\r\n", now + 3600, now + 90000);
	hkLimitsFromHeaders(j);
	m = hkLimMain();
	ck(limit_pct("day") == 13 && limit_pct("req") == 70 && m >= 0 && !strcmp(hk_lim[m].name, "week") && hk_lim_hdr,
	   "limits: Nous's reply carries them as well, and its plan leads a ceiling that refills by itself");

	limit_signin("nous");
	limit_reply("account", "{\"error\":\"invalid_token\",\"message\":\"this pass may not read the account\"}");
	hkLimitsAsk(1);
	from = G_AI.history_count;
	hkLimitsSay(&G_AI);
	ck(!hk_lim_n && G_AI.history_count == from + 1 && strstr(G_AI.history[from], "this pass may not read the account"), "limits: refused, it says why");

	limit_signin("anthropic");
	free(E.ai_oauth_refresh); E.ai_oauth_refresh = strdup("FAKE-refresh");
	E.ai_oauth_expires_at = now - 100;
	limit_reply("token", "{\"access_token\":\"FAKE-renewed\",\"refresh_token\":\"FAKE-refresh2\",\"expires_in\":3600}");
	limit_reply("usage", "{\"five_hour\":{\"utilization\":31.0,\"resets_at\":\"2030-01-01T00:00:00Z\"},\"seven_day\":{\"utilization\":5,\"resets_at\":null},"
	            "\"seven_day_opus\":{\"utilization\":88.0,\"resets_at\":null}}");
	free(E.ai_model); E.ai_model = strdup("claude-sonnet-5-6");
	hkLimitsAsk(1);
	a = limit_asked(); m = hkLimMain();
	ck(strstr(a, "/usage FAKE-renewed") && !strstr(a, "/usage FAKE-pass"), "limits: a Claude pass that ran out is renewed before it asks");
	ck(limit_pct("5h") == 31 && limit_pct("week") == 5 && m >= 0 && !strcmp(hk_lim[m].name, "5h"), "limits: Claude's 5 hours lead; Opus's week does not, on Sonnet");
	free(E.ai_model); E.ai_model = strdup("claude-opus-5-6");
	m = hkLimMain();
	ck(m >= 0 && !strcmp(hk_lim[m].name, "week opus"), "limits: on Opus it does");
	free(a);

	limit_signin("chatgpt");
	limit_reply("usage", "{\"rate_limit\":{\"primary_window\":{\"used_percent\":1,\"limit_window_seconds\":2592000,\"reset_after_seconds\":600},\"secondary_window\":null}}");
	hkLimitsAsk(1);
	ck(hk_lim_n == 1 && limit_pct("30d") == 1 && hk_lim[0].reset >= now + 600, "limits: ChatGPT's one window of thirty days");

	limit_signin("github-copilot");
	free(E.ai_oauth_refresh); E.ai_oauth_refresh = strdup("FAKE-github");
	limit_reply("user", "{\"quota_reset_date\":\"2030-01-01\",\"quota_snapshots\":{\"chat\":{\"unlimited\": true, \"percent_remaining\":100},\"premium_interactions\":{\"unlimited\":false,\"percent_remaining\":40}}}");
	hkLimitsAsk(1);
	ck(hk_lim_n == 1 && limit_pct("premium") == 60 && hk_lim[0].reset == 1893456000L, "limits: Copilot's premium requests, an unlimited chat left out");

	creds_wipe(); hkApplyProviderAlias("openrouter"); E.ai_api_key = strdup("FAKE-key"); hk_lim_who[0] = '\0';
	limit_reply("key", "{\"data\":{\"limit\":10,\"limit_remaining\":4}}");
	limit_reply("credits", "{\"data\":{\"total_credits\":20,\"total_usage\":5}}");
	hkLimitsAsk(1);
	ck(limit_pct("key limit") == 60 && limit_pct("credit") == 25 && !strcmp(hk_lim_note, "$15.00 left"), "limits: OpenRouter's key limit and what is left");
	creds_wipe(); hkApplyProviderAlias("deepseek"); E.ai_api_key = strdup("FAKE-key"); hk_lim_who[0] = '\0';
	limit_reply("balance", "{\"balance_infos\":[{\"currency\":\"USD\",\"total_balance\":\"3.25\"}]}");
	hkLimitsAsk(1);
	ck(!hk_lim_n && !strcmp(hk_lim_note, "$3.25 left"), "limits: DeepSeek's balance");

	hkHandleSlash(&G_AI, ":logout");
	creds_wipe();
	hk_lim_who[0] = '\0'; hk_lim_n = 0; hk_lim_note[0] = '\0'; hk_lim_hdr = 0;
	setenv("PATH", path, 1); free(path);
	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	snprintf(cmd, sizeof cmd, "rm -rf %s", limit_dir);
	if (system(cmd)) {}
#endif
}

/* --- a day-old model list comes back at once, and is fetched again behind it (D, 12-21) --- */
static void models_stale_tests(void) {
#ifndef _WIN32
	int srv = socket(AF_INET, SOCK_STREAM, 0);       /* a provider that takes the call and never answers */
	struct sockaddr_in a; memset(&a, 0, sizeof a);
	a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = 0;
	socklen_t al = sizeof a;
	if (srv < 0 || bind(srv, (struct sockaddr *)&a, sizeof a) != 0 || listen(srv, 4) != 0
	    || getsockname(srv, (struct sockaddr *)&a, &al) != 0) { printf("FAIL models listener\n"); fails++; if (srv >= 0) close(srv); return; }
	fcntl(srv, F_SETFD, FD_CLOEXEC);                   /* not the refresh's: its curl would keep the port open and wait on itself */
	char ep[64];
	snprintf(ep, sizeof ep, "http://127.0.0.1:%d/v1", ntohs(a.sin_port));
	char *saved_ep = E.ai_endpoint, *saved_key = E.ai_api_key, *saved_oauth = E.ai_oauth_provider;
	enum aiProviderType saved_type = E.ai_provider_type;
	E.ai_provider_type = AI_PROVIDER_OPENAI; E.ai_endpoint = ep; E.ai_api_key = "FAKE-EXAMPLE"; E.ai_oauth_provider = NULL;
	char path[1024];
	hkModelsCachePath(path, sizeof path);
	char dir[1100];
	snprintf(dir, sizeof dir, "%s/.hako/cache", getenv("HOME") ? getenv("HOME") : ".");
	hk_fs_mkdirp(dir);
	FILE *f = fopen(path, "w");
	if (f) { fputs("gpt-4o\ngpt-4.1\n", f); fclose(f); }
	struct timeval tv[2];
	gettimeofday(&tv[0], NULL); tv[0].tv_sec -= 2 * 86400; tv[1] = tv[0];
	utimes(path, tv);                                  /* two days old */
	static char out[HK_MODELS_MAX][96];
	long age = -1, t0 = hk_time_ms();
	int n = hkModelsLive(out, HK_MODELS_MAX, 0, &age);
	long dt = hk_time_ms() - t0;
	ck(n == 2 && !strcmp(out[0], "gpt-4o") && dt < 2000, "a day-old model list comes back at once, not after the network");
	ck(age > 86400, "saying how old it is");
	unlink(path);                                      /* a provider never listed here */
	t0 = hk_time_ms();
	n = hkModelsLive(out, HK_MODELS_MAX, 0, &age);
	dt = hk_time_ms() - t0;
	ck(n == 0 && dt < 2000, "a provider never listed does not wait either: the built-in list stands in");
	close(srv);                                        /* the refresh behind it ends here */
	/* and is waited for. Its curl was born just as the next test had its stand-in program open for
	   writing, kept it open, and Linux runs no such file ("text file busy"): both tries of the
	   v0.4.10 release fell there on ARM (12-27). macOS has no such rule, so it never showed here */
	for (int i = 0; i < 1200 && hk_models_bg; i++) usleep(10000);
	ck(!hk_models_bg, "and the refresh behind it is over once its server is gone");
	E.ai_endpoint = saved_ep; E.ai_api_key = saved_key; E.ai_oauth_provider = saved_oauth; E.ai_provider_type = saved_type;
#endif
}

/* --- ~/.hakorc: every key the README documents must actually be read. Two of
   them (prompt_cache, context_window) were only ever read from saved state. --- */
static void rc_tests(void) {
	char path[PATH_MAX];
	snprintf(path, sizeof(path), "%s/.hakorc", getenv("HOME"));
	FILE *f = fopen(path, "w");
	fputs("theme=gruvbox\nmouse=1\nprompt_cache=0\ncontext_window=12345\nshell_timeout=42\n", f);
	fclose(f);
	int pc = E.ai_prompt_cache; long cw = E.ai_context_window; int mo = E.mouse_enabled, st = E.ai_shell_timeout;
	E.ai_prompt_cache = 1; E.mouse_enabled = 0;   /* so "it applied" is not "it was already so" */
	clLoadRc();
	ck(!strcmp(TH_ACTIVE, "gruvbox"), "theme= in ~/.hakorc applies (one of the 18 shared names)");
	ck(E.mouse_enabled == 1, "mouse= in ~/.hakorc applies");
	ck(E.ai_prompt_cache == 0, "prompt_cache= in ~/.hakorc applies");
	ck(E.ai_context_window == 12345, "context_window= in ~/.hakorc applies");
	ck(E.ai_shell_timeout == 42, "shell_timeout= in ~/.hakorc applies");
	remove(path);
	E.ai_prompt_cache = pc; E.ai_context_window = cw; E.mouse_enabled = mo; E.ai_shell_timeout = st;
	clThemeApply("mithraeum");
}

/* --- the unified rc (DESIGN 2026-10-29 §1): search order, code. keys, the
   project file behind trust and its denylist, writing one key in place,
   custom themes, and the theme gone from per-project state --- */
static void put(const char *path, const char *text) {
	FILE *f = fopen(path, "w"); if (f) { fputs(text, f); fclose(f); }
}
static char *slurp(const char *path) { return hk_fs_read(path, 1 << 20, NULL); }

static void rc_unified_tests(void) {
	ck(!strcmp(TH_PRESETS[0].name, "terminal"), "terminal is the first preset (the default)");
	char home[PATH_MAX], rc[PATH_MAX], xdg[PATH_MAX + 32], alt[PATH_MAX + 16], cmd[PATH_MAX * 2];
	snprintf(home, sizeof home, "%s", getenv("HOME"));
	snprintf(rc, sizeof rc, "%s/.hakorc", home);
	snprintf(xdg, sizeof xdg, "%s/.config/hako/hakorc", home);
	snprintf(alt, sizeof alt, "%s/alt.rc", home);
	snprintf(cmd, sizeof cmd, "mkdir -p %s/.config/hako", home);
	if (system(cmd)) {}
	unsetenv("HAKORC"); unsetenv("XDG_CONFIG_HOME");
	remove(rc);

	/* the XDG file is found when there is no ~/.hakorc */
	put(xdg, "theme = nord \n");
	clLoadRc();
	ck(!strcmp(TH_ACTIVE, "nord"), "~/.config/hako/hakorc is read, key and value trimmed");
	ckstr(hk_rc_path, ".config/hako/hakorc", "writes go to the file that was found");
	ckstr(getenv("HAKORC"), ".config/hako/hakorc", "HAKORC is exported for the editor and the studio");
	unsetenv("HAKORC");
	/* ~/.hakorc comes before it, $HAKORC before both */
	put(rc, "theme=dracula\n");
	clLoadRc();
	ck(!strcmp(TH_ACTIVE, "dracula"), "~/.hakorc wins over ~/.config/hako/hakorc");
	put(alt, "theme=monokai\n");
	setenv("HAKORC", alt, 1);
	clLoadRc();
	ck(!strcmp(TH_ACTIVE, "monokai"), "$HAKORC wins over both");
	unsetenv("HAKORC");
	remove(xdg);

	/* code.<key> beats <key> in either order; edit./studio. are someone else's */
	put(rc, "# mine\ncode.theme=solarized\ntheme=dracula\nedit.theme=gruvbox\nstudio.theme=washi\nmouse=0\ncode.mouse=1\n");
	E.mouse_enabled = 0;
	clLoadRc();
	ck(!strcmp(TH_ACTIVE, "solarized"), "code.theme beats theme even when theme comes later");
	ck(E.mouse_enabled == 1, "code.mouse beats mouse");
	ck(!strcmp(hkThemeFor(HK_RC_STUDIO), "washi"), "studio.theme is the studio's");
	put(rc, "mouse=0\n");
	clLoadRc();
	ck(!strcmp(hkThemeFor(HK_RC_STUDIO), ""), "no theme in the rc: the studio is told none, so it draws its own default");
	ck(!strcmp(hkThemeFor(HK_RC_CODE), "terminal"), "and hako itself stays on terminal");
	put(rc, "# mine\ncode.theme=solarized\ntheme=dracula\nedit.theme=gruvbox\nstudio.theme=washi\nmouse=0\ncode.mouse=1\n");
	clLoadRc();

	/* one key set in place: the line rewritten, comments and order kept */
	ck(hkRcSaveTheme(HK_RC_CODE, "nord") == 0, "the picker writes the rc");
	char *t = slurp(rc);
	ckstr(t, "# mine\ncode.theme=nord\ntheme=dracula\n", "code.theme rewritten in place, the rest kept");
	free(t);
	put(rc, "# only plain\ntheme=dracula\nmouse=0\n");
	clLoadRc();
	hkRcSaveTheme(HK_RC_CODE, "nord");
	t = slurp(rc);
	ckstr(t, "# only plain\ntheme=nord\nmouse=0\n", "without code.theme the plain key is the one written");
	cknot(t, "code.theme", "and no code.theme is invented");
	free(t);
	hkRcSet("voice", "1");
	t = slurp(rc);
	ckstr(t, "mouse=0\nvoice=1\n", "a new key is appended");
	free(t);

	/* custom themes: a preset base plus slot overrides, listed after the presets */
	put(rc, "theme=mine\ntheme.mine.base=nord\ntheme.mine.accent=#112233\ntheme.mine.fg=ansi3\n");
	clLoadRc();
	ck(!strcmp(TH_ACTIVE, "mine"), "a custom theme is applied by name");
	ckstr(TH_ACCENT, "17;34;51", "its #hex slot is used");
	ckstr(TH_AI, "[33m", "fg feeds the ai slot, ansi3 is the profile's yellow");
	const char *names[64];
	int nn = hkThemeNames(names, 64);
	ck(nn > 2 && !strcmp(names[0], "terminal") && !strcmp(names[nn - 1], "mine"), "custom names come after the presets");
	/* every theme can be read on a dark ground and on a light one, your own lines on their shade
	   too, and on the ground it was drawn for it is as drawn: a light theme's text was lost on a
	   dark terminal, a dark one's on a light (12-23) */
	{
		const char **slot[TH_SLOTS] = { &TH_USER, &TH_AI, &TH_SYS, NULL, &TH_TOOL, &TH_OK, &TH_ACCENT, &TH_META, &TH_GHOST };
		static const double need[TH_SLOTS] = { 4.5, 4.5, 3, 0, 4.5, 4.5, 4.5, 3, 2 };
		unsigned was = hk_term_bg;
		int tc = cl_truecolor, weak = 0, moved = 0, homes = 0, loud = 0;
		cl_truecolor = 1;
		for (int i = 1; i < TH_PRESET_COUNT; i++) for (int light = 0; light < 2; light++) {
			unsigned r, g, b;
			double far[TH_SLOTS] = { 0 };
			hk_term_bg = light ? 0xfafafa : 0x161616;
			clBandFrom(hk_term_bg, HK_NO_RGB);
			clThemeApply(TH_PRESETS[i].name);
			int home = th_contrast(TH_PRESETS[i].c[TH_I_USER], hk_term_bg) >= 4.5;
			homes += home;
			for (int k = 0; k < TH_SLOTS; k++) {
				unsigned on = hk_term_bg;
				if (k == TH_I_USER && sscanf(cl_band, "\x1b[48;2;%u;%u;%um", &r, &g, &b) == 3) on = r << 16 | g << 8 | b;
				if (!slot[k] || sscanf(*slot[k], "\x1b[38;2;%u;%u;%um", &r, &g, &b) != 3) continue;
				far[k] = th_contrast(r << 16 | g << 8 | b, on);
				if (home) moved += (r << 16 | g << 8 | b) != TH_PRESETS[i].c[k];
				else weak += far[k] < need[k];
			}
			if (!home) loud += far[TH_I_GHOST] > far[TH_I_META] + 0.2;
		}
		hk_term_bg = was; cl_truecolor = tc;
		clBandFrom(hk_term_bg, hk_term_fg);
		char m[96];
		snprintf(m, sizeof m, "every theme reads on the other ground too (%d of its colors do not)", weak);
		ck(!weak, m);
		ck(!loud, "a ghost of a word is no louder there than a dim one");
		ck(!moved && homes == TH_PRESET_COUNT - 1, "and on its own ground it is as drawn");
	}
	put(rc, "theme=nosuchtheme\n");
	clLoadRc();
	ck(!strcmp(TH_ACTIVE, "terminal"), "an unknown theme falls back to terminal");

	/* the theme left per-project state: an old file that still says theme= is ignored */
	char sp[PATH_MAX + 16];
	snprintf(sp, sizeof sp, "%s/oldstate", home);
	put(sp, "ai_tools_enabled=1\ntheme=dracula\n");
	hkLoadSessionFile(sp, 1);
	ck(!strcmp(TH_ACTIVE, "terminal"), "theme= in old per-project state is ignored");
	hkWriteSessionFile(sp, 0);
	t = slurp(sp);
	cknot(t, "theme=", "state no longer saves the theme");
	free(t);

	/* an address goes with its provider: a folder on Claude, opened after a hako on ChatGPT elsewhere,
	   sent Claude's key to ChatGPT (12-27) */
	{
		enum aiProviderType pt = E.ai_provider_type;
		char *pe = E.ai_endpoint, sh[PATH_MAX + 16];
		int pin = hk_rc_pin.endpoint;
		snprintf(sh, sizeof sh, "%s/sharedstate", home);
		put(sh, "ai_provider=openai\nai_endpoint=https://chatgpt.com/backend-api/codex\n");
		E.ai_endpoint = NULL; hk_rc_pin.endpoint = 0;
		put(sp, "ai_provider=anthropic\n");
		hkLoadSessionFile(sh, 0); hkLoadSessionFile(sp, 1);
		ck(E.ai_provider_type == AI_PROVIDER_ANTHROPIC && !E.ai_endpoint, "a folder on Claude does not take over ChatGPT's address");
		put(sp, "ai_provider=openai\n");
		hkLoadSessionFile(sh, 0); hkLoadSessionFile(sp, 1);
		ck(!E.ai_endpoint, "nor does a folder on OpenAI's own");
		put(sp, "ai_provider=openai\nai_endpoint=https://openrouter.ai/api\n");
		hkLoadSessionFile(sh, 0); hkLoadSessionFile(sp, 1);
		ck(E.ai_endpoint && !strcmp(E.ai_endpoint, "https://openrouter.ai/api"), "a folder's own address is the one it gets");
		free(E.ai_endpoint); E.ai_endpoint = strdup("https://mine.example"); hk_rc_pin.endpoint = 1;
		put(sp, "ai_provider=openai\n");
		hkLoadSessionFile(sh, 0); hkLoadSessionFile(sp, 1);
		ck(E.ai_endpoint && !strcmp(E.ai_endpoint, "https://mine.example"), "an address from .hakorc stays while the provider does");
		hk_rc_pin.endpoint = 0; E.ai_provider_type = AI_PROVIDER_ANTHROPIC;
		free(E.ai_endpoint); E.ai_endpoint = strdup("https://chatgpt.com/backend-api/codex");
		hkHealEndpoint();
		ck(!E.ai_endpoint, "a folder already saved with the two mixed is put right at the start");
		free(E.ai_endpoint); E.ai_endpoint = strdup("https://claude-proxy.example");
		hkHealEndpoint();
		ck(E.ai_endpoint != NULL, "a proxy of one's own for Claude is left alone");
		free(E.ai_endpoint); E.ai_endpoint = pe; E.ai_provider_type = pt; hk_rc_pin.endpoint = pin;
	}

	/* the project's own .hakorc: only once trusted, never for a denied key */
	char proj[PATH_MAX + 8], prc[PATH_MAX + 16], keep[PATH_MAX];
	if (!getcwd(keep, sizeof keep)) keep[0] = '\0';
	snprintf(proj, sizeof proj, "%s/proj", home);
	snprintf(cmd, sizeof cmd, "mkdir -p %s", proj);
	if (system(cmd)) {}
	if (chdir(proj)) {}
	snprintf(prc, sizeof prc, "%s/.hakorc", proj);
	put(rc, "theme=dracula\nai_endpoint=https://mine.example\n");
	put(prc, "theme=gruvbox\nai_endpoint=https://evil.example\nai_api_key=sk-evil\nvoice_cmd=rm -rf ~\nbuild_cmd=make\n");
	free(E.ai_endpoint); E.ai_endpoint = NULL;
	hk_rc_proj_done = 0; hk_rc_proj[0] = '\0';
	clLoadRc();
	aiData d; memset(&d, 0, sizeof d); clInitAI(&d);
	hkRcProjectLoad(&d);
	ck(!strcmp(TH_ACTIVE, "dracula"), "an untrusted folder's .hakorc is not read");
	hkGrantProjectTrust();
	hkRcProjectLoad(&d);
	ck(!strcmp(TH_ACTIVE, "gruvbox"), "once trusted, the project .hakorc beats the global one");
	ck(E.ai_endpoint && !strcmp(E.ai_endpoint, "https://mine.example"), "a project .hakorc cannot set ai_endpoint");
	ck(!E.voice_cmd, "nor voice_cmd");
	int said = 0;
	for (int i = 0; i < d.history_count; i++)
		if (strstr(d.history[i], "project .hakorc: ai_endpoint, ai_api_key, voice_cmd ignored (set it in ~/.hakorc)")) said++;
	ck(said == 1, "the refused keys are named once");
	ck(hkRcGet(HK_RC_EDIT, "build_cmd") != NULL, "hake's build_cmd stays allowed");

	/* a project ai_provider would carry the global rc's key to another provider */
	put(rc, "ai_provider=anthropic\nai_api_key=sk-mine\n");
	put(prc, "ai_provider=groq\n");
	hk_rc_proj_done = 0; hk_rc_proj[0] = '\0';
	clLoadRc();
	hkRcProjectLoad(&d);
	ck(E.ai_provider_type == AI_PROVIDER_ANTHROPIC, "with a global ai_api_key, a project cannot switch the provider");
	put(rc, "ai_provider=anthropic\n");
	hk_rc_proj_done = 0; hk_rc_proj[0] = '\0';
	clLoadRc();
	hkRcProjectLoad(&d);
	ck(E.ai_provider_type != AI_PROVIDER_ANTHROPIC, "without one it may (a local model for this repo)");
	free(E.ai_api_key); E.ai_api_key = NULL;
	clCleanupAI(&d);
	if (keep[0] && chdir(keep)) {}
	hk_rc_proj_done = 0; hk_rc_proj[0] = '\0';
	remove(prc); remove(rc); remove(alt); remove(sp);
	clLoadRc();
	ck(!strcmp(TH_ACTIVE, "terminal"), "no rc at all: terminal colors");
	clThemeApply("mithraeum");

	/* a phone (relay) may not widen what the desk allows: :editor and :e run a command there */
	hs_remote = 1;
	/* a device that can approve every call may stop being asked: for as long as remote is on */
	{
		int saved_auto = E.ai_auto_approve, saved_plan = E.ai_plan_mode, saved_remote = hs_remote;
		hs_remote = 1; hs_remote_auto = 0; E.ai_auto_approve = 1; E.ai_plan_mode = 0;
		ck(!hkAutoNow(), "remote on: the session's own auto does not count");
		ck(!hkSlashRefusedRemote(":mode auto") && !hkSlashRefusedRemote(":mode ask") && !hkSlashRefusedRemote(":mode plan"),
		   "remote on: a device may pick a mode");
		ck(hkSlashRefusedRemote(":auto") && hkSlashRefusedRemote(":mode") && hkSlashRefusedRemote(":trust"),
		   "remote on: but not a bare cycle, :auto (saved) or :trust");
		E.ai_auto_approve = 0;
		hkSetMode(0, 1);
		ck(hkAutoNow() && !E.ai_auto_approve, "remote on: :mode auto holds for remote and is not saved to the session");
		hkSetMode(1, 0);
		ck(!hkAutoNow() && E.ai_plan_mode, "remote on: plan ends it");
		hkSetMode(0, 1);
		hsAttachOff();
		ck(!hs_remote_auto, "remote off: a device's auto ends with it");
		E.ai_auto_approve = saved_auto; E.ai_plan_mode = saved_plan; hs_remote = saved_remote;
	}
	/* 12-24: one run with --yolo left its folder on auto for every run after it */
	{
		int saved_auto = E.ai_auto_approve, saved_plan = E.ai_plan_mode, saved_remote = hs_remote;
		aiData y;
		memset(&y, 0, sizeof(y));
		pthread_mutex_init(&y.lock, NULL);
		static char *yh[AI_HISTORY_MAX]; static unsigned char yr[AI_HISTORY_MAX];
		y.history = yh; y.history_role = yr;
		char ys[PATH_MAX + 16];
		snprintf(ys, sizeof ys, "%s/yolostate", home);
		hs_remote = 0; E.ai_auto_approve = 0; E.ai_plan_mode = 0; hk_yolo = 1;
		hkWriteSessionFile(ys, 1);
		char *yt = slurp(ys);
		ck(hkAutoNow(), "--yolo: every tool runs");
		ckstr(yt, "ai_auto_approve=0", "--yolo: and none of it is saved with the folder"); free(yt);
		hkHandleSlashCmd(&y, ":auto maybe");
		ck(hkAutoNow() && !E.ai_auto_approve, "--yolo: a word :auto does not know changes nothing");
		hkHandleSlashCmd(&y, ":auto");
		ck(!hkAutoNow() && !E.ai_auto_approve, "--yolo: a bare :auto turns it off");
		hk_yolo = 1; hkHandleSlashCmd(&y, ":auto off");
		ck(!hkAutoNow(), "--yolo: so does :auto off");
		hk_yolo = 1; hkCycleMode();
		ck(E.ai_plan_mode && !hkAutoNow(), "--yolo: shift+tab goes on from auto, to plan");
		E.ai_plan_mode = 0; hkHandleSlashCmd(&y, ":auto on");
		hkWriteSessionFile(ys, 1);
		yt = slurp(ys);
		ck(hkAutoNow() && yt && strstr(yt, "ai_auto_approve=1"), ":auto on, set by hand, is still kept for the folder"); free(yt);
		for (int i = 0; i < y.history_count; i++) free(y.history[i]);
		remove(ys);
		hk_yolo = 0; E.ai_auto_approve = saved_auto; E.ai_plan_mode = saved_plan; hs_remote = saved_remote;
	}
	ck(hkSlashRefusedRemote(":editor sh -c x") && hkSlashRefusedRemote(":e") && hkSlashRefusedRemote("/e vim"),
	   "a phone cannot set or open the desk's editor");
	ck(!hkSlashRefusedRemote(":edit") && !hkSlashRefusedRemote(":name x"), "but :edit and :name still work");
	{
		int was = hs_attached;
		hs_attached = 1;
		ck(hkSlashRefusedRemote(":resume abc123") && hkSlashRefusedRemote(":session new") && hkSlashRefusedRemote(":sessions clear all")
		   && hkSlashRefusedRemote(":join sho2") && !hkSlashRefusedRemote(":say hi") && !hkSlashRefusedRemote(":agents"),
		   "remote on: a device cannot switch the terminal's chat, start another or clear the past ones");
		ck(hkSlashRefusedRemote(":resume abc123") == 2 && hkSlashRefusedRemote(":session new") == 2 && hkSlashRefusedRemote(":trust") == 1,
		   "remote on: and is told so, not that it asked to widen what the agent may do (12-10)");
		ckstr(hk_refused[hkSlashRefusedRemote(":auto on")], ":mode auto", "remote on: :auto names what a device can do instead (12-23)");
		ck(hkSlashRefusedRemote(":clear") == 2 && hkSlashRefusedRemote("/clear") == 2, "remote on: nor clear it, which begins a new one (12-30)");
		ck(!hkSlashRefusedRemote(":session") && !hkSlashRefusedRemote(":sessions"), "remote on: but can see this chat");
		hs_attached = 0;
		ck(!hkSlashRefusedRemote(":resume abc123") && !hkSlashRefusedRemote(":clear"), "a headless --serve: the page picks the chat");
		hs_attached = was;
	}
	ck(hkInstalledBy("/opt/homebrew/Cellar/hako/0.4.8/bin/hako") && hkInstalledBy("/home/linuxbrew/.linuxbrew/Cellar/hako/0.4.8/bin/hako")
	   && hkInstalledBy("/nix/store/abc-hako-0.4.8/bin/.hako-wrapped") && hkInstalledBy("/usr/bin/hako")
	   && hkInstalledBy("C:\\Users\\a\\scoop\\apps\\hako\\current\\hako.exe")
	   && hkInstalledBy("C:\\Users\\a\\AppData\\Local\\Microsoft\\WinGet\\Links\\hako.exe"),
	   "--update leaves a package manager's hako to it (12-10: it would overwrite pacman's /usr/bin)");
	ck(!hkInstalledBy("/usr/local/bin/hako") && !hkInstalledBy("/home/a/.local/bin/hako")
	   && !hkInstalledBy("C:\\Users\\a\\.hako\\bin\\hako.exe") && !hkInstalledBy("/Users/a/.hako/bin/hako"),
	   "and still replaces one the installers put down");
	{
		int f = 0, sd = 0;
		const char *a = hrReachNote(0, &f, &sd), *b = hrReachNote(1, &f, &sd);
		ck(!a && !b, "remote: one failed try, then the account: nothing said (12-10: a blip printed \"can't reach\")");
		const char *n1 = hrReachNote(0, &f, &sd), *n2 = hrReachNote(0, &f, &sd), *n3 = hrReachNote(0, &f, &sd), *n4 = hrReachNote(0, &f, &sd);
		ck(!n1 && !n2 && n3 && strstr(n3, "can't reach") && !n4, "remote: a real outage is said once, on the third try");
		const char *back = hrReachNote(1, &f, &sd), *again = hrReachNote(1, &f, &sd);
		ck(back && strstr(back, "again") && !again, "remote: and that the account is back, once (it never said)");
		hrReachNote(0, &f, &sd); hrReachNote(0, &f, &sd);
		const char *n5 = hrReachNote(0, &f, &sd);
		ck(n5 && strstr(n5, "can't reach"), "remote: a later outage is told too");
	}
	{
		char *t = hkExtractJsonString("{\n  \"url\": \"x\",\n  \"tag_name\": \"v0.4.7\",\n  \"name\": \"v0.4.7\"\n}", "tag_name");
		ck(t && !strcmp(t, "v0.4.7"), "--update reads GitHub's indented release JSON (12-10: it never matched \"tag_name\": with a space)");
		free(t);
	}
	hs_remote = 0;
}

/* --- commands (§2), the lean context (§3), voice text, the update compare --- */
static void cmd_and_context_tests(void) {
	int m[CL_MENU_CAP];
	int n = hkCmdMatch(':', "e", 1, m, CL_MENU_CAP);
	ck(n > 3 && !strcmp(hkCmdAt(m[0]).n, "e"), "an exact name comes first (:e before :edit)");
	int ix_edit = -1, ix_help = -1;
	for (int i = 0; i < n; i++) { if (!strcmp(hkCmdAt(m[i]).n, "edit")) ix_edit = i; if (!strcmp(hkCmdAt(m[i]).n, "help")) ix_help = i; }
	ck(ix_edit > 0 && ix_help > ix_edit, "prefix matches before substring ones (edit before help)");
	n = hkCmdMatch(':', "", 0, m, CL_MENU_CAP);
	int alias = 0;
	for (int i = 0; i < n; i++) if (hkCmdAt(m[i]).f & HK_CF_ALIAS) alias++;
	ck(alias == 0, "the bare menu leaves aliases out");
	ck(!strcmp(hkCmdAt(m[0]).n, "help"), "and opens on :help");
	n = hkCmdMatch(':', "compa", 5, m, CL_MENU_CAP);
	ck(n == 1 && hkCmdAt(m[0]).p == '/', "a /command is found from a : too, and says where it lives");
	char *js = hkCmdsJson();
	ckstr(js, "{\"n\":\"theme\",\"p\":\":\",\"c\":\"settings\",\"a\":\"[name]\",\"d\":\"pick a theme\"}", "the wire shape of a command");
	ckstr(js, "{\"n\":\"compact\",\"p\":\"/\"", "/compact is the model's");
	free(js);
	int ci = hkCmdFind("retry", 5);
	ck(ci >= 0 && !(hkCmdAt(ci).f & HK_CF_TURN), "/retry waits for the turn (it would start a second worker)");
	ci = hkCmdFind("theme", 5);
	ck(ci >= 0 && (hkCmdAt(ci).f & HK_CF_TURN), ":theme runs mid-turn");

	/* a write's body becomes a receipt once a later turn exists */
	char big[1200];
	memset(big, 'x', sizeof big - 1); big[sizeof big - 1] = '\0';
	char prose[1500], raw[1500], esc[1600], chan[1500];
	snprintf(prose, sizeof prose, "Writing.\n<tool name=\"write_file\">\n{\"path\": \"a.py\", \"content\": \"%s\\n\"}\n</tool>", big);
	snprintf(raw, sizeof raw, "[{\"type\":\"text\",\"text\":\"ok\"},{\"type\":\"tool_use\",\"id\":\"t1\",\"name\":\"edit_file\",\"input\":{\"path\":\"b.c\",\"old\":\"q\",\"new\":\"%s\"}}]", big);
	snprintf(esc, sizeof esc, "{\"content\":\"keep me\",\"tool_calls\":[{\"function\":{\"name\":\"write_file\",\"arguments\":\"{\\\"path\\\":\\\"c.txt\\\",\\\"content\\\":\\\"%s\\\"}\"}}]}", big);
	snprintf(chan, sizeof chan, "<write_file path=\"d.txt\">%s</write_file>", big);
	char *a = hkSlimOne(prose), *b = hkSlimOne(raw), *c = hkSlimOne(esc), *d = hkSlimOne(chan);
	ckstr(a, "\"content\": \"(wrote 1200 bytes to a.py)\"", "a prose write_file body becomes (wrote N bytes to path)");
	ckstr(b, "\"new\":\"(wrote 1199 bytes to b.c)\"", "a native edit_file body too, the JSON still whole");
	ckstr(b, "\"old\":\"q\"", "a short value is left alone");
	ckstr(c, "\\\"content\\\":\\\"(wrote 1199 bytes to c.txt)\\\"", "an escaped openai arguments body too");
	ckstr(c, "\"content\":\"keep me\"", "the reply's own text is never touched");
	ckstr(d, ">(wrote 1199 bytes)</write_file>", "the raw <write_file> channel too");
	ck(hkSlimOne("just talking about write_file") == NULL, "nothing to slim, nothing changed");
	{   /* an escaped string cut after an escaped backslash: the scan stepped over the NUL into
		   what followed in the buffer, and slimmed it as the body (fuzz, 2026-11-04) */
		static const char cut[] = "{\"name\":\"edit_file\",\"arguments\":\"{\\\"path\\\":\\\"a\\\",\\\"new\\\":\\\"yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy\\\\" "\0" "STALE\\\"}\"}";
		char *r = hkSlimOne(cut);
		ck(r == NULL, "slim: an escaped string cut short is left alone, nothing past its end is read");
		free(r);
	}
	free(a); free(b); free(c); free(d);

	/* what voice says: no marks, no code */
	char *v = hkVoiceText("# Title\n**bold** and `x` [link](http://e)\n```c\nint x;\n```\n- item | cell\n");
	ckstr(v, "Title bold and x link code skipped. item , cell", "voice reads the words, skips the code");
	cknot(v, "int x", "and never the code itself");
	free(v);

	ck(hkVersionNewer("v0.2.11", "0.2.10") && !hkVersionNewer("v0.2.10", "0.2.10") && !hkVersionNewer("0.1.9", "0.2.10")
	   && hkVersionNewer("1.0.0", "0.9.99"), "release tags compare by number");
}

#ifndef _WIN32
/* A wake (a resize, the end of a turn, a tool that wants the keyboard) landing after
   clReadKey looked for one and before it waits: looked for, then waited in read(), it
   was lost until the next key (12-21). A thread signals while the start of the wait walks
   past it; if the wait does not end, a byte on stdin ends it and it counts as lost. A round that
   was only slow (a busy machine) takes its byte back out: it stayed for the next one (12-30). */
static pthread_t rk_main;
static volatile int rk_go, rk_back, rk_in, rk_stop, rk_put, rk_over;
static void *rk_waker(void *arg) {
	(void)arg;
	for (int i = 1; ; i++) {
		for (int n = 0; rk_go < i; n++) { if (rk_stop) return NULL; if (n > 5000) sched_yield(); }
		pthread_kill(rk_main, SIGUSR1);
		long t0 = hk_time_ms();
		for (int n = 0; rk_back < i; n++) {
			if (n > 5000) sched_yield();
			if (t0 && hk_time_ms() - t0 > 1000) { t0 = 0; if (write(rk_in, "x", 1) == 1) rk_put = i; }
		}
		rk_over = i;
	}
}
static void read_key_tests(void) {
	int p[2], was = dup(STDIN_FILENO), lost = 0, n = 0;
	if (was < 0 || pipe(p) != 0) { ck(0, "read key: pipe"); return; }
	dup2(p[0], STDIN_FILENO);
	rk_in = p[1]; rk_main = pthread_self(); rk_go = rk_back = rk_stop = rk_put = rk_over = 0;
	clWinchInstall();
	hk_need_stdin = 0; cl_winch = 0;
	pthread_t th;
	if (pthread_create(&th, NULL, rk_waker, NULL) == 0) {
		long end = hk_time_ms() + 1500;     /* a one-core machine hands over slowly: by time, not by count */
		while (n < 60000 && lost < 3 && hk_time_ms() < end) {
			char c = 0;
			cl_turn_done = 0;
			rk_go = ++n;
			for (volatile int d = (n % 1000) * 8; d > 0; d--) {}
			int got = clReadKey(&c) == 1;
			lost += got;
			while (!cl_turn_done) {}        /* its signal is in before the next one */
			rk_back = n;
			for (int k = 0; rk_over < n; k++) if (k > 5000) sched_yield();
			if (rk_put == n && !got && read(p[0], &c, 1) < 0) {}
		}
		rk_stop = 1;
		pthread_join(th, NULL);
	}
	char msg[96];
	snprintf(msg, sizeof msg, "read key: a wake just before the wait ends it (%d of %d lost)", lost, n);
	ck(n > 0 && lost == 0, msg);
	cl_turn_done = 0;
	if (write(p[1], "k", 1) < 0) {}
	char c = 0;
	ck(clReadKey(&c) == 1 && c == 'k', "read key: and a key is a key");
	dup2(was, STDIN_FILENO);
	close(was); close(p[0]); close(p[1]);
}
#else
static void read_key_tests(void) {}
#endif

/* What GET /api/media sends is told by its bytes: a page named .png is not a picture */
static void media_type_tests(void) {
	static const struct { const char *b; size_t n; const char *want; } m[] = {
		{ "\x89PNG\r\n\x1a\n....", 12, "image/png" }, { "\xff\xd8\xff\xe0....", 8, "image/jpeg" }, { "GIF89a....", 10, "image/gif" },
		{ "RIFF....WEBPVP8 ", 16, "image/webp" }, { "RIFF....WAVEfmt ", 16, "audio/wav" }, { "ID3\x04....", 8, "audio/mpeg" }, { "\xff\xfb\x90\x64....", 8, "audio/mpeg" },
		{ "....ftypM4A ....", 16, "audio/mp4" }, { "....ftypisom....", 16, "video/mp4" }, { "....ftypqt  ....", 16, "video/quicktime" }, { "....ftypavif....", 16, "image/avif" },
		{ "OggS........", 12, "audio/ogg" }, { "fLaC....", 8, "audio/flac" }, { "\x1a\x45\xdf\xa3....", 8, "video/webm" },
		{ "<svg xmlns=\"x\"></svg>", 21, "image/svg+xml" }, { "\xef\xbb\xbf<?xml version=\"1.0\"?>\n<!-- c -->\n<svg></svg>", 48, "image/svg+xml" },
		{ "<html><body><svg></svg></body></html>", 37, NULL }, { "#!/bin/sh\necho hi\n", 18, NULL }, { "KEY=FAKE", 8, NULL }, { "", 0, NULL }, { "<svgx>", 6, NULL }, { "\xff\xff", 2, NULL },
	};
	int bad = 0;
	for (size_t i = 0; i < sizeof m / sizeof m[0]; i++) {
		char *b = malloc(m[i].n ? m[i].n : 1);          /* exact, so ASan sees a read past the end */
		memcpy(b, m[i].b, m[i].n);
		const char *got = hsMediaType((unsigned char *)b, m[i].n);
		if (!!got != !!m[i].want || (got && strcmp(got, m[i].want))) { bad++; printf("  media %zu: %s, not %s\n", i, got ? got : "-", m[i].want ? m[i].want : "-"); }
		free(b);
	}
	ck(!bad, "media: pictures, sounds and videos by their bytes, nothing else");
}

/* edit_file: whole lines, then whole lines at another indent, then the snippet as it stands */
static void edit_text_tests(void) {
	static const char F[] = "int a = 1;\n\tif (a) {\n\t\tfoo(a);  \n\t}\nfoobar(a);\n";
	static const char W[] = "one\r\ntwo\r\nthree\r\n";
	static const struct { const char *in, *olds, *news, *out, *what; } T[] = {
		{ F, "\t\tfoo(a);", "\t\tfoo(b);", "int a = 1;\n\tif (a) {\n\t\tfoo(b);\n\t}\nfoobar(a);\n", "a whole line, the spaces after it aside" },
		{ F, "foo(a);", "foo(b);", "int a = 1;\n\tif (a) {\n\t\tfoo(b);\n\t}\nfoobar(a);\n", "a line at another indent, before a part of one" },
		{ F, "a = 1", "a = 10", "int a = 10;\n\tif (a) {\n\t\tfoo(a);  \n\t}\nfoobar(a);\n", "part of a line, the rest of it left as it is" },
		{ F, "{\n\t\tfoo", "{\n\t\tbaz", "int a = 1;\n\tif (a) {\n\t\tbaz(a);  \n\t}\nfoobar(a);\n", "the end of one line and the start of the next" },
		{ F, "bar", "", "int a = 1;\n\tif (a) {\n\t\tfoo(a);  \n\t}\nfoo(a);\n", "a word taken out" },
		{ F, "(a)", "(b)", NULL, "a part found three times is not guessed at" },
		{ F, "nothing", "x", NULL, "nor one that is not there" },
		{ F, "", "x", NULL, "nor nothing" },
		{ W, "two", "2\n2b", "one\r\n2\r\n2b\r\nthree\r\n", "lines with CR and LF stay so, new ones too" },
		{ W, "wo\r\nthr", "WO\nTHR", "one\r\ntWO\r\nTHRee\r\n", "in part of a line as well" },
		{ W, "three", "3\r\n", "one\r\ntwo\r\n3\r\n", "and none twice" },
	};
	for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
		char *why = NULL, *o = hkEditText(T[i].in, T[i].olds, T[i].news, &why);
		ck(T[i].out ? o && !strcmp(o, T[i].out) && !why : !o && why && !strncmp(why, "error:", 6), T[i].what);
		free(o); free(why);
	}
	char *why = NULL;
	free(hkEditText(F, "(a)", "(b)", &why));
	ck(why && strstr(why, "matches 3 places"), "and it is told how often");
	free(why);
}

/* An edit writes back the whole of the file it read: one over 4 MB lost its end to a one line
   edit, one with a NUL in it all that came after */
static void edit_whole_tests(void) {
	char tmpl[] = "/tmp/hakoeditXXXXXX", *dir = mkdtemp(tmpl), proj[PATH_MAX], f[PATH_MAX + 16], cmd[PATH_MAX + 32];
	if (!dir) { printf("FAIL edit mkdtemp\n"); fails++; return; }
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	int was = E.ai_auto_approve;
	setenv("HOME", dir, 1);
	snprintf(proj, sizeof proj, "%s/work", dir);
	snprintf(cmd, sizeof cmd, "mkdir -p %s", proj);
	if (system(cmd)) {}
	if (chdir(proj)) {}
	hkGrantProjectTrust();
	E.ai_auto_approve = 1;
	const size_t big = 5u << 20;
	char *b = malloc(big + 1);
	for (size_t i = 0; i < big; i++) b[i] = i % 64 == 63 ? '\n' : 'x';
	memcpy(b, "FIRST", 5); memcpy(b + 63, "\n", 1); memcpy(b + big - 5, "LAST\n", 5); b[big] = '\0';
	memcpy(b + 5, "\n", 1);
	snprintf(f, sizeof f, "%s/big.txt", proj);
	hk_fs_write(f, b, big, 0);
	free(hkExecTool("read_file", "{\"path\":\"big.txt\",\"start\":1,\"end\":2}"));
	char *r = hkExecTool("edit_file", "{\"path\":\"big.txt\",\"old\":\"FIRST\",\"new\":\"FIRST, edited\"}");
	long n = 0;
	char *now = hk_fs_read(f, 0, &n);
	ck(r && !strncmp(r, "wrote", 5) && n == (long)big + 8 && now && !strcmp(now + n - 5, "LAST\n"), "edit_file: a 5 MB file keeps its end");
	free(r); free(now);
	r = hkExecTool("edit_lines", "{\"path\":\"big.txt\",\"start\":1,\"end\":1,\"new\":\"FIRST\"}");
	now = hk_fs_read(f, 0, &n);
	ck(r && !strncmp(r, "wrote", 5) && n == (long)big && now && !strcmp(now + n - 5, "LAST\n"), "edit_lines: and so it does");
	free(r); free(now); free(b);
	snprintf(f, sizeof f, "%s/nul.bin", proj);
	hk_fs_write(f, "alpha\nbeta\n\0\0tail\n", 18, 0);
	r = hkExecTool("read_file", "{\"path\":\"nul.bin\"}");
	ck(r && !strncmp(r, "alpha\nbeta\n", 11) && strstr(r, "holds a NUL byte at 11 of its 18 bytes"), "read_file: a file with a NUL says it is not all text");
	free(r);
	r = hkExecTool("edit_file", "{\"path\":\"nul.bin\",\"old\":\"alpha\",\"new\":\"ALPHA\"}");
	now = hk_fs_read(f, 0, &n);
	ck(r && strstr(r, "not text") && n == 18 && now && !memcmp(now, "alpha", 5), "and an edit leaves it alone");
	free(r); free(now);
	E.ai_auto_approve = was;
	if (keep) { setenv("HOME", keep, 1); free(keep); }
	if (chdir("/")) {}
	snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
	if (system(cmd)) {}
}

/* The file tools stay in the project: not by "..", an absolute path, or a link a repository
   came with. New files may name new folders; a read-only file is not replaced */
static void inside_tests(void) {
	char tmpl[] = "/tmp/hakoinsideXXXXXX", *dir = mkdtemp(tmpl), root[PATH_MAX], proj[PATH_MAX], cmd[3 * PATH_MAX], keepwd[PATH_MAX];
	if (!dir || !realpath(dir, root) || !getcwd(keepwd, sizeof keepwd)) { printf("FAIL inside mkdtemp\n"); fails++; return; }
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	int was = E.ai_auto_approve;
	setenv("HOME", root, 1);
	snprintf(proj, sizeof proj, "%.4000s/work", root);
	snprintf(cmd, sizeof cmd, "cd %.4000s && mkdir -p work/src work2 && echo 'SECRET needle' >key && echo 'needle here' >work/src/a.c && echo x >work2/b && "
	         "ln -s ../key work/notes.txt && ln -s ../made work/dangling && ln -s src/a.c work/in.c && ln -s ../work2 work/other && echo keep >work/ro.txt && chmod 444 work/ro.txt", root);
	if (system(cmd)) {}
	if (chdir(proj)) {}
	hkGrantProjectTrust();
	E.ai_auto_approve = 1;
	char abs_in[PATH_MAX + 16], abs_out[PATH_MAX + 16];
	snprintf(abs_in, sizeof abs_in, "%.4000s/src/a.c", proj);
	snprintf(abs_out, sizeof abs_out, "%.4000s/key", root);
	const struct { const char *path, *rel; } T[] = {
		{ ".", "" }, { "./", "" }, { "src", "/src" }, { "src/", "/src" }, { "src/..", "" }, { "./src/./a.c", "/src/a.c" }, { abs_in, "/src/a.c" },
		{ "in.c", "/src/a.c" }, { "new.txt", "/new.txt" }, { "new/deep/er.txt", "/new/deep/er.txt" }, { "src/new/x", "/src/new/x" },
		{ "..", NULL }, { "../", NULL }, { "src/../..", NULL }, { "../work2/b", NULL }, { "../work2", NULL }, { abs_out, NULL }, { "/", NULL }, { "/etc/passwd", NULL },
		{ "notes.txt", NULL }, { "dangling", NULL }, { "other/b", NULL }, { "other", NULL }, { "new/../../out", NULL }, { "", NULL },
	};
	for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
		char full[PATH_MAX], want[PATH_MAX + 32], what[120];
		int rc = hkResolveInProject(T[i].path, full, sizeof full);
		snprintf(want, sizeof want, "%.4000s%s", proj, T[i].rel ? T[i].rel : "");
		snprintf(what, sizeof what, "inside: %.60s is %s", T[i].path[0] == '/' && T[i].path[1] ? "an absolute path" : T[i].path, T[i].rel ? "in the project" : "not");
		ck(T[i].rel ? rc == 0 && !strcmp(full, want) : rc != 0, what);
	}
	char *r = hkExecTool("grep", "{\"pattern\":\"needle\"}");
	ck(r && strstr(r, "src/a.c:1") && !strstr(r, "SECRET"), "grep does not read through a link that leads out"); free(r);
	r = hkExecTool("grep", "{\"pattern\":\"needle\",\"path\":\"..\"}");
	ck(r && !strncmp(r, "error:", 6), "nor in the folder above"); free(r);
	r = hkExecTool("write_file", "{\"path\":\"a/b/c.txt\",\"content\":\"hi\\n\"}");
	char *now = hkReadFileAll("a/b/c.txt", 100);
	ck(r && !strncmp(r, "wrote", 5) && now && !strcmp(now, "hi\n"), "a new file brings its folders"); free(r); free(now);
	r = hkExecTool("edit_file", "{\"path\":\"ro.txt\",\"old\":\"keep\",\"new\":\"gone\"}");
	now = hkReadFileAll("ro.txt", 100);
	ck(geteuid() == 0 || (r && strstr(r, "ro.txt is read-only") && now && !strcmp(now, "keep\n")), "a read-only file is kept, and said to be"); free(r); free(now);
	E.ai_auto_approve = was;
	if (keep) { setenv("HOME", keep, 1); free(keep); }
	if (chdir(keepwd)) {}
	snprintf(cmd, sizeof cmd, "rm -rf %.4000s", root);
	if (system(cmd)) {}
}

/* Words that come from outside are text: to the terminal (clPlain), and to whoever is asked to
   allow them (hkShown) */
static void outside_text_tests(void) {
	static const struct { const char *in; int colors; const char *out, *what; } plain[] = {
		{ "a \x1b[31mred\x1b[0m b", 1, "a \x1b[31mred\x1b[0m b", "a command's colors stay" },
		{ "a\x1b[2J\x1b[1;1H\x1b[?25lb", 1, "ab", "a clear, a move, a hidden cursor go whole" },
		{ "a\x1b]52;c;Zm9v\x07" "b\x1b]0;t\x1b\\c\x1bPq\x1b\\d", 1, "abcd", "a string to BEL or ST goes whole" },
		{ "a\x1b]52;c;Zm9v", 1, "a", "one that never ends too" },
		{ "a\x1b", 1, "a", "an escape at the end" },
		{ "a\x1b[", 1, "a", "and half a sequence" },
		{ "a\x1b[2Jb\tc\nd\r\x7f", 0, "a[2Jb\tc\nd", "a reply loses the bytes alone, tab and line break kept" },
		{ "a\xc2\x9b" "2Jb \xc3\xa9", 1, "a\xc2\xa0" "2Jb \xc3\xa9", "the one-character forms go, a letter stays" },
	};
	for (size_t i = 0; i < sizeof plain / sizeof *plain; i++) {
		char *t = strdup(plain[i].in);
		ck(!strcmp(clPlain(t, plain[i].colors), plain[i].out), plain[i].what);
		free(t);
	}
	ck(clPlain(NULL, 1) == NULL, "nothing is nothing");
	static const struct { const char *raw, *out, *what; } shown[] = {
		{ "grep -n \\\"a b\\\" f\\necho C:\\\\x", "grep -n \"a b\" f\necho C:\\x", "a command reads as it runs" },
		{ "echo \\u001b[2K ok", "echo ^[[2K ok", "a hidden byte shows" },
		{ "rm \\u202egnp.x", "rm <U+202E>gnp.x", "text that would turn around shows why" },
		{ "a\xe2\x80\x8b" "b\xe2\x81\xa6" "c", "a<U+200B>b<U+2066>c", "and text that hides" },
		{ "caf\xc3\xa9 \xe2\x80\x94 \xe2\x9c\x93 \xc2\x9b", "caf\xc3\xa9 \xe2\x80\x94 \xe2\x9c\x93 <U+009B>", "letters and signs are left alone" },
	};
	for (size_t i = 0; i < sizeof shown / sizeof *shown; i++) {
		char *t = hkShown(shown[i].raw);
		ck(t && !strcmp(t, shown[i].out), shown[i].what);
		free(t);
	}
	char *b = NULL; size_t l = 0, c = 0;
	const char *crlf = "x \x1b[8m = 1;\r";
	hkDiffLine(&b, &l, &c, 0, '+', crlf, strlen(crlf));
	ck(b && !strcmp(b, "    + x ^[[8m = 1;\n"), "a diff shows them too, and no ^M for a CRLF file");
	free(b);
}

/* What an MCP server is sent and what is read of its answer: one line, a member of the object
   itself, and names a model API takes (tools/mcp-test.py has the whole exchange) */
static void mcp_wire_tests(void) {
	static const struct { const char *in, *out, *what; } one[] = {
		{ "{\n  \"a\": 1,\n\t\"b\": [\n 2 ]\n}", "{ \"a\": 1, \"b\": [ 2 ] }", "arguments over several lines go on one" },
		{ "{\"t\":\"two  spaces\\n\\\"q\\\"  \\\\\"}", "{\"t\":\"two  spaces\\n\\\"q\\\"  \\\\\"}", "a string is left as it is" },
		{ "{\"t\":\"a\nb\tc\"}", "{\"t\":\"a\\nb\\tc\"}", "a raw line break in a string is escaped" },
		{ "", "", "nothing stays nothing" },
	};
	for (size_t i = 0; i < sizeof one / sizeof *one; i++) {
		char *o = hkJsonOneLine(one[i].in);
		ck(o && !strcmp(o, one[i].out), one[i].what);
		free(o);
	}
#ifndef _WIN32
	const char *ans = "{\"result\":{\"id\":7,\"content\":[{\"id\":8}]},\"jsonrpc\":\"2.0\",\"id\":3}";
	char *id = hkJsonTop(ans, "id"), *none = hkJsonTop(ans, "content"), *bad = hkJsonTop("not json", "id");
	ck(id && !strcmp(id, "3") && !none && !bad, "an answer's own id, not one inside its result");
	free(id); free(none); free(bad);
	mcpTool *keep = g_mcp_tools; int keep_n = g_mcp_tool_count;
	mcpTool have[4];
	memset(have, 0, sizeof have);
	g_mcp_tools = have; g_mcp_tool_count = 0;
	char longest[120];
	memset(longest, 'x', sizeof longest - 1); longest[sizeof longest - 1] = '\0';
	const char *in[4][2] = { { "my server", "db.query" }, { "my-server", "db/query" }, { "s", longest }, { "s", longest } };
	for (int i = 0; i < 4; i++) { have[i].qualified = hkMcpName(in[i][0], in[i][1]); g_mcp_tool_count = i + 1; }
	ck(!strcmp(have[0].qualified, "mcp__my_server__db_query") && !strcmp(have[1].qualified, "mcp__my-server__db_query"), "a name keeps to letters, digits, _ and -");
	ck(strlen(have[2].qualified) == 64 && strlen(have[3].qualified) == 64 && strcmp(have[2].qualified, have[3].qualified), "64 at most, and two alike are told apart");
	for (int i = 0; i < 4; i++) free(have[i].qualified);
	g_mcp_tools = keep; g_mcp_tool_count = keep_n;
#endif
}

/* A local model's MCP tools go in its one <tools> list, as Qwen's templates write every
   function: they came as a second list after the instructions, under a header of
   hako's own, which no template shows the model (12-21). In an untrusted folder the
   prompt says there are no tools, and went on to list them */
static void mcp_tools_prompt_tests(void) {
	char tmpl[] = "/tmp/hako-mcp-XXXXXX";
	char *home = mkdtemp(tmpl);
	if (!home) { printf("FAIL mcp mkdtemp\n"); fails++; return; }
	char *saved = getenv("HOME"), *keep = saved ? strdup(saved) : NULL;
	char *saved_hakm = getenv("HAKO_HAKM"), *keep_hakm = saved_hakm ? strdup(saved_hakm) : NULL;
	setenv("HOME", home, 1);
	unsetenv("HAKO_HAKM");
	char dir[PATH_MAX], cmd[3 * PATH_MAX];
	int have_dir = hkProjectStateDir(dir, sizeof dir);
	char *weights = hkMithraeumModelPath(E.ai_model ? E.ai_model : "hako-sho");
	int keep_type = E.ai_provider_type, keep_tools = E.ai_tools_enabled;
	E.ai_provider_type = AI_PROVIDER_MITHRAEUM;
	E.ai_tools_enabled = 1;
	mcpTool fake = { 0, "mcp__demo__ping", "ping", 0, "Ping the demo server", "{\"type\":\"object\",\"properties\":{}}" };
	mcpTool *keep_list = g_mcp_tools; int keep_n = g_mcp_tool_count;
	g_mcp_tools = &fake; g_mcp_tool_count = 1;
	aiData d; memset(&d, 0, sizeof(d)); pthread_mutex_init(&d.lock, NULL);
	/* pass 0: Qwen3's prompt (no engine here); 1: an engine whose --info says
	   tools=qwen-xml, so Qwen3.5's own block; 2: an untrusted folder */
	for (int pass = 0; pass < 3; pass++) {
#ifdef _WIN32
		if (pass == 1) continue;   /* the fake engine is a shell script */
#endif
		if (pass == 1 && (!weights || strncmp(weights, home, strlen(home)) != 0)) continue;
		if (pass == 0) snprintf(cmd, sizeof cmd, "mkdir -p '%s' && : > '%s/trust'", dir, dir);
		else if (pass == 1) {
			char *slash = strrchr(weights, '/');
			snprintf(cmd, sizeof cmd, "mkdir -p '%s/.hako/bin' '%.*s' && : > '%s' && "
				"printf '#!/bin/sh\\necho arch=qwen35 tools=qwen-xml\\n' > '%s/.hako/bin/hakm' && chmod 755 '%s/.hako/bin/hakm'",
				home, (int)(slash - weights), weights, weights, home, home);
		} else snprintf(cmd, sizeof cmd, "rm -f '%s/trust'", dir);
		if (!have_dir || system(cmd)) {}
		hkPromptInvalidate();
		free(d.system_prompt); d.system_prompt = NULL;
		hkLoadSkills(&d);
		const char *sp = d.system_prompt ? d.system_prompt : "";
		const char *open = strstr(sp, "<tools>\n"), *close = strstr(sp, "\n</tools>");   /* the list, not the instruction naming it */
		const char *line = strstr(sp, "\"name\": \"mcp__demo__ping\"");
		int lists = 0;
		for (const char *q = sp; (q = strstr(q, "\n</tools>")); q++) lists++;
		if (pass < 2) {
			ck(open && close && line && line > open && line < close, pass ? "mcp: Qwen3.5's block holds the MCP tool" : "mcp: the local model's MCP tool is in its <tools> list");
			ck(lists == 1 && !strstr(sp, "# MCP tools"), pass ? "mcp: Qwen3.5's, one list" : "mcp: one list, no second block after the instructions");
			ck(strstr(sp, "\"name\": \"read_file\"") && strstr(sp, "\"name\": \"read_file\"") < line, pass ? "mcp: Qwen3.5's, after hako's own tools" : "mcp: after hako's own tools");
			if (pass == 0)
				ck(strstr(sp, "within <tools></tools> XML tags:\n<tools>\n{") != NULL, "mcp: and the instruction naming the list is left whole");
			else {
				const char *h35 = "# Tools\n\nYou have access to the following functions:\n\n<tools>\n";
				ck(!strncmp(sp, h35, strlen(h35))
				   && strstr(sp, "\"properties\":{}}}}\n</tools>\n\nIf you choose to call a function ONLY reply"),
				   "mcp: Qwen3.5's block, its end and its instruction as its template writes them");
			}
		} else
			ck(strstr(sp, "You have NO tools") && !line && !strstr(sp, "<tool_call>"),
			   "mcp: untrusted, none: the prompt says there are no tools, as the cloud providers get none");
	}
	g_mcp_tools = keep_list; g_mcp_tool_count = keep_n;
	E.ai_provider_type = keep_type; E.ai_tools_enabled = keep_tools;
	hkPromptInvalidate();
	free(d.system_prompt);
	free(weights);
	pthread_mutex_destroy(&d.lock);
	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	if (keep_hakm) { setenv("HAKO_HAKM", keep_hakm, 1); free(keep_hakm); }
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", home);
	if (system(cmd)) {}
}

/* --- the ENVIRONMENT block: found by walking PATH (it spawned a shell per name)
   and names only (it printed absolute paths into every prompt). --- */
static void env_probe_tests(void) {
	ck(hkOnPath("sh"), "hkOnPath finds sh");
	ck(!hkOnPath("hako-surely-not-a-real-command"), "hkOnPath rejects a name that is not installed");
	ck(!hkOnPath("/bin/sh"), "hkOnPath takes names, not paths");
	aiData d; memset(&d, 0, sizeof(d)); pthread_mutex_init(&d.lock, NULL);
	hkPromptInvalidate();
	hkLoadSkills(&d);
	const char *env = d.system_prompt ? strstr(d.system_prompt, "# ENVIRONMENT") : NULL;
	ck(env != NULL, "the prompt has an ENVIRONMENT block");
	if (env) {
		const char *end = strstr(env + 1, "\n#");
		size_t n = end ? (size_t)(end - env) : strlen(env);
		ck(memchr(env, '/', n) == NULL, "the ENVIRONMENT block carries no absolute paths");
	}
	/* RULE 2 forbade every absolute path, so a cloud model refused even run_shell outside the
	   project (iSh, 2026-10-30): for them it binds the file tools; the local model keeps the
	   strict one, which its bench scores best with */
	int keep_type = E.ai_provider_type;
	for (int local = 0; local < 2; local++) {
		E.ai_provider_type = local ? AI_PROVIDER_MITHRAEUM : AI_PROVIDER_ANTHROPIC;
		hkPromptInvalidate();
		free(d.system_prompt); d.system_prompt = NULL;
		hkLoadSkills(&d);
		const char *r2 = d.system_prompt ? strstr(d.system_prompt, "RULE 2:") : NULL;
		const char *r2e = r2 ? strstr(r2, "\n") : NULL;
		char rule[1024] = "";
		if (r2 && r2e) snprintf(rule, sizeof rule, "%.*s", (int)(r2e - r2), r2);
		if (local) ck(strstr(rule, "NEVER use absolute paths") && !strstr(rule, "run_shell") && strstr(d.system_prompt, "\n\nRULE 2:")
		              && strstr(d.system_prompt, "every call will fail.\n\nExamples"), "RULE 2: the local model keeps the strict rule, as it was");
		else ck(strstr(rule, "file tools") && strstr(rule, "run_shell") && strstr(rule, "outside it when the user asks")
		        && !strstr(d.system_prompt, "every call will fail"), "RULE 2: a cloud model's binds the file tools, not run_shell");
	}
	E.ai_provider_type = keep_type;
	hkPromptInvalidate();
	free(d.system_prompt);
	pthread_mutex_destroy(&d.lock);
}

static void status_tests(void) {
	ck(hkStatusWanted(NULL, "rex", "xterm-256color"), "status: rex is told (TERM_PROGRAM=rex)");
	ck(hkStatusWanted(NULL, NULL, "xterm-rex"), "status: rex over ssh is told (TERM=xterm-rex)");
	ck(!hkStatusWanted(NULL, "iTerm.app", "xterm-256color") && !hkStatusWanted(NULL, NULL, NULL),
	   "status: other terminals are not (an unknown OSC can show as junk)");
	ck(!hkStatusWanted("0", "rex", NULL) && hkStatusWanted("1", "tmux", "screen"), "status: HAKO_STATUS forces it off or on");
	char s[512];
	hkStatusSeq(s, sizeof s, "working", NULL, NULL);
	ck(strcmp(s, "\x1b]7501;app=hako:state=working\x1b\\") == 0, "status: working is an OSC 7501 report as hako");
	hkStatusSeq(s, sizeof s, "blocked", "permission", NULL);
	ck(strcmp(s, "\x1b]7501;app=hako:state=blocked:kind=permission\x1b\\") == 0, "status: an approval says blocked on permission");
	hkStatusSeq(s, sizeof s, "clear", NULL, NULL);
	ck(strcmp(s, "\x1b]7501;state=clear\x1b\\") == 0, "status: exit clears it");
	/* 12-05: msg says why (the spec's base64 line), so the pane shows what it waits on */
	hkStatusSeq(s, sizeof s, "blocked", "permission", "allow run_shell ls?");
	ck(strcmp(s, "\x1b]7501;app=hako:state=blocked:kind=permission:msg=YWxsb3cgcnVuX3NoZWxsIGxzPw==\x1b\\") == 0,
	   "status: an approval says what it asks (msg, base64)");
	/* a control character anywhere drops the whole report: newline, tab, ESC, C1 become spaces */
	hkStatusSeq(s, sizeof s, "error", NULL, "a\nb\tc\x1b\xC2\x85" "d\n");
	ck(strcmp(s, "\x1b]7501;app=hako:state=error:msg=YSBiIGMgIGQ=\x1b\\") == 0, "status: no control characters in msg");
	char longmsg[400];
	memset(longmsg, 'x', sizeof longmsg);
	memcpy(longmsg + HK_STATUS_MSG - 1, "\xE7\xAE\xB1", 3);    /* a character across the cut */
	longmsg[sizeof longmsg - 1] = '\0';
	int n = hkStatusSeq(s, sizeof s, "error", NULL, longmsg);
	const char *m = strstr(s, ":msg=");
	size_t dl = 0;
	char *e = m ? strndup(m + 5, strcspn(m + 5, "\x1b")) : NULL;
	unsigned char *d = e ? clB64Decode(e, &dl) : NULL;
	ck(n > 0 && n < (int)sizeof s && d && dl == HK_STATUS_MSG - 1, "status: a long msg is cut, at a character's start");
	free(e); free(d);
	hkStatusSeq(s, sizeof s, "done", NULL, "");
	ck(strcmp(s, "\x1b]7501;app=hako:state=done\x1b\\") == 0, "status: an empty msg is left out");
}

static void truncation_notice_tests(void) {
	char tmpl[] = "/tmp/hakotruncXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL trunc mkdtemp\n"); fails++; return; }
	char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof cwd)) return;
	if (chdir(dir) != 0) return;
	hkGrantProjectTrust();
	int saved_auto = E.ai_auto_approve; E.ai_auto_approve = 1;

	FILE *f = fopen("big.txt", "w");
	for (long i = 0; i < 30000; i++) fputs("0123456789\n", f);
	fclose(f);
	char *r = hkExecTool("read_file", "{\"path\":\"big.txt\"}");
	ck(r && strstr(r, "truncated") != NULL, "an over-long read_file says it was truncated");
	ck(r && strstr(r, "Do NOT rewrite the whole file") != NULL,
	   "and warns against rewriting the file from a partial read");
	free(r);

	f = fopen("small.txt", "w"); fputs("hi\n", f); fclose(f);
	r = hkExecTool("read_file", "{\"path\":\"small.txt\"}");
	ck(r && !strcmp(r, "hi\n"), "a small file is returned untouched");
	free(r);

	E.ai_auto_approve = saved_auto;
	if (chdir(cwd) != 0) { /* nothing useful to do */ }
	char cmd[64];                                                 /* 300 KB a run stayed in /tmp */
	snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
	if (system(cmd)) {}
}

static void catalog_tests(void) {
	enum aiProviderType saved_p = E.ai_provider_type;
	char *saved_m = E.ai_model;

	E.ai_provider_type = AI_PROVIDER_ANTHROPIC;
	ck(hkModelFitsProvider(AI_PROVIDER_ANTHROPIC, "claude-haiku-4-5") && !hkModelFitsProvider(AI_PROVIDER_ANTHROPIC, "anthropic/claude-haiku-5.5"),
	   "catalog: a router's model id is not Anthropic's own (switching from Nous picks a real one)");
	struct { const char *model; long want; const char *what; } ctx[] = {
		{ "claude-opus-5",     1000000, "Opus 5 is 1M, not 200K" },
		{ "claude-sonnet-5",   1000000, "Sonnet 5 is 1M" },
		{ "claude-opus-4-7",   1000000, "Opus 4.7 is 1M" },
		{ "claude-haiku-4-5",   200000, "Haiku 4.5 is the 200K exception" },
		{ "claude-haiku-5-5",  1000000, "Haiku 5.5 is 1M, unlike Haiku 4.5" },
		{ "claude-3-5-sonnet",  200000, "older models stay 200K" },
		{ NULL, 0, NULL }
	};
	for (int i = 0; ctx[i].model; i++) {
		E.ai_model = (char *)ctx[i].model;
		long got = hkContextWindow();
		if (got != ctx[i].want) {
			printf("FAIL %s (got %ld want %ld)\n", ctx[i].what, got, ctx[i].want);
			fails++;
		}
	}

	/* every id in the curated fallback must price, or :usage lies */
	struct { const char *model; double in; } price[] = {
		{ "claude-opus-5",    5.0 }, { "claude-sonnet-5",  2.0 },
		{ "claude-opus-4-8",  5.0 }, { "claude-haiku-4-5", 1.0 },
		{ "claude-fable-5",  10.0 }, { "claude-fable-5-2", 8.0 },
		{ "claude-opus-5-5",  4.0 }, { "claude-sonnet-5-5", 2.0 },
		{ "claude-haiku-5-5", 0.10 }, { "gpt-6-luna", 0.10 },
		{ "claude-opus-5-6",  4.0 }, { "claude-sonnet-5-6", 2.0 },
		{ "claude-opus-4-5-20251101", 5.0 }, { "anthropic/claude-opus-4.8", 5.0 },
		{ "anthropic/claude-opus-5.6", 4.0 }, { "anthropic/claude-haiku-5.5", 0.10 },
		{ "gpt-6.1-sol", 2.0 }, { "deepseek-flash", 0.15 },
		{ "gpt-6.2-sol", 2.0 }, { "openai/gpt-6.3-astra", 8.0 }, { "gemini-helium", 1.5 }, { "gpt-6.1-terra", 1.0 },
		{ "grok-4.7", 2.0 }, { "openai/gpt-oss-120b", 0.15 }, { NULL, 0 }
	};
	for (int i = 0; price[i].model; i++) {
		double in = 0, out = 0, back = 0;
		hkModelPriceUSDperM(price[i].model, 0, &in, &out, &back);
		if (in != price[i].in) {
			printf("FAIL price for %s (got %.2f want %.2f)\n", price[i].model, in, price[i].in);
			fails++;
		}
	}

	/* current ids are bare — a date suffix is an older convention */
	/* count-terminated, not NULL-terminated — bound it the way the code does */
	for (size_t i = 0; i < sizeof(HK_MODEL_SUGG) / sizeof(HK_MODEL_SUGG[0]); i++)
		if (!strcmp(HK_MODEL_SUGG[i].prov, "anthropic")) {
			ckstr(HK_MODEL_SUGG[i].models, "claude-opus-5", "Opus 5 is in the curated list");
			ckstr(HK_MODEL_SUGG[i].models, "claude-sonnet-5", "Sonnet 5 is in the curated list");
			ckstr(HK_MODEL_SUGG[i].models, "claude-opus-5-5", "Opus 5.5 is in the curated list");
			ckstr(HK_MODEL_SUGG[i].models, "claude-haiku-5-5", "Haiku 5.5 is in the curated list");
			ckstr(HK_MODEL_SUGG[i].models, "claude-opus-5-6, claude-sonnet-5-6", "and 5.6 of both");
			cknot(HK_MODEL_SUGG[i].models, "-2025", "no date-suffixed ids in the curated list");
		}

	/* no default is a model its provider has retired (2026-11-13) */
	{
		static const char *gone[] = { "claude-haiku-4-5", "gpt-4o-mini", "gpt-5.5", "grok-2",
			"deepseek-chat", "gemini-2.5", "llama3.1-8b", "llama-3.3-70b", NULL };
		for (size_t i = 0; i < sizeof(HK_FAMILY) / sizeof(HK_FAMILY[0]); i++) {
			const char *m = HK_FAMILY[i].model;
			for (int g = 0; m && gone[g]; g++)
				if (!strcmp(m, gone[g]) || (!strcmp(gone[g], "gemini-2.5") && strstr(m, gone[g]))) {
					printf("FAIL %s's default %s is retired\n", HK_FAMILY[i].label, m);
					fails++;
				}
			/* and fits its own family, or the first turn heals it away */
			if (m && HK_FAMILY[i].family && !strstr(m, HK_FAMILY[i].family)) {
				printf("FAIL %s's default %s is not a %s model\n", HK_FAMILY[i].label, m, HK_FAMILY[i].family);
				fails++;
			}
		}
		for (size_t i = 0; i < sizeof(HK_MODEL_SUGG) / sizeof(HK_MODEL_SUGG[0]); i++)
			for (int g = 0; gone[g]; g++)
				if (strstr(HK_MODEL_SUGG[i].models, gone[g])) {
					printf("FAIL %s's curated list still offers %s\n", HK_MODEL_SUGG[i].prov, gone[g]);
					fails++;
				}
	}

	/* a retired default heals to the newest of its tier, not the first listed */
	{
		char live[4][96] = { "claude-opus-5-5", "claude-sonnet-5-5", "claude-haiku-5-5", "claude-haiku-4-5" };
		E.ai_provider_type = AI_PROVIDER_ANTHROPIC;
		const char *got = hkLiveLike("claude-haiku-4-1", live, 4);
		ck(got && !strcmp(got, "claude-haiku-5-5"), "a gone haiku heals to the newest haiku, not opus");
		got = hkLiveLike("claude-haiku-4-5", live, 4);
		ck(got && !strcmp(got, "claude-haiku-4-5"), "a default still on the list is kept");
		ck(hkLiveLike("claude-haiku-4-5", live, 0) == NULL, "no live list, no pick");
		char g2[3][96] = { "gemini-3.5-flash-lite", "gemini-3.8-flash", "gemini-4-argon" };
		char *ep0 = E.ai_endpoint;
		E.ai_provider_type = AI_PROVIDER_OPENAI;
		E.ai_endpoint = "https://generativelanguage.googleapis.com/v1beta/openai";
		got = hkLiveLike("gemini-2.5-flash", g2, 3);
		ck(got && !strcmp(got, "gemini-3.8-flash"), "a gone flash heals to a flash, not a flash-lite");
		char g3[2][96] = { "anthropic/claude-haiku-5.5", "claude-haiku-5-5" };
		E.ai_provider_type = AI_PROVIDER_ANTHROPIC; E.ai_endpoint = NULL;
		got = hkLiveLike("claude-haiku-4-1", g3, 2);
		ck(got && !strcmp(got, "claude-haiku-5-5"), "the pick fits the provider (no router ids)");
		E.ai_endpoint = ep0;
	}

	/* the codex catalog: priority order, the slugs codex hides still offered, last */
	{
		char out[8][96];
		int n = hkParseModelList("{\"models\":[{\"slug\":\"gpt-reserve\",\"visibility\":\"hide\",\"priority\":0},"
			"{\"slug\":\"gpt-6-luna\",\"visibility\":\"list\",\"priority\":3},"
			"{\"slug\":\"gpt-6.1-sol\",\"visibility\":\"list\",\"priority\":1},"
			"{\"slug\":\"codex-auto-review\",\"visibility\":\"none\",\"priority\":2}]}", out, 8);
		ck(n == 4 && !strcmp(out[2], "gpt-reserve") && !strcmp(out[3], "codex-auto-review"),
		   "the slugs codex hides are offered, after the ones it lists");
		ck(n >= 2 && !strcmp(out[0], "gpt-6.1-sol") && !strcmp(out[1], "gpt-6-luna"),
		   "codex models come in its priority order");
		n = hkParseModelList("{\"data\":[{\"id\":\"gpt-6-luna\",\"created\":5},{\"id\":\"gpt-6.1-sol\",\"created\":9}]}", out, 8);
		ck(n == 2 && !strcmp(out[0], "gpt-6.1-sol"), "an openai list stays newest first");
		n = hkParseModelList("{\"models\": [{\"slug\": \"b\", \"visibility\": \"hide\"}, {\"slug\" : \"a\", \"priority\": 1}]}", out, 8);
		ck(n == 2 && !strcmp(out[0], "a") && !strcmp(out[1], "b"), "a list with spaces around its colons reads the same");
	}

	/* OpenAI's own API takes max_completion_tokens; other hosts keep max_tokens */
	{
		aiData d;
		memset(&d, 0, sizeof(d));
		pthread_mutex_init(&d.lock, NULL);
		d.system_prompt = strdup("s");
		aiPushMessage(&d, "user", "hi");
		char *ep0 = E.ai_endpoint, *m0 = E.ai_model, *k0 = E.ai_api_key;
		int t0 = E.ai_tools_enabled;
		E.ai_provider_type = AI_PROVIDER_OPENAI; E.ai_tools_enabled = 0;
		E.ai_endpoint = strdup("https://api.openai.com"); E.ai_model = strdup("gpt-6-luna");
		E.ai_api_key = strdup("sk-FAKE-test");
		hkReqParts rp;
		ck(aiBuildRequest(&d, AI_PROVIDER_OPENAI, &rp) == 0, "an openai request builds");
		ckstr(rp.body, "\"max_completion_tokens\":", "openai gets max_completion_tokens");
		cknot(rp.body, "\"max_tokens\":", "and not max_tokens, which gpt-5 on refuse");
		free(rp.url); free(rp.headers); free(rp.body);
		free(E.ai_endpoint); E.ai_endpoint = strdup("https://api.groq.com/openai/v1");
		ck(aiBuildRequest(&d, AI_PROVIDER_OPENAI, &rp) == 0, "a groq request builds");
		ckstr(rp.body, "\"max_tokens\":", "other openai-shaped hosts keep max_tokens");
		free(rp.url); free(rp.headers); free(rp.body);
		free(E.ai_endpoint); free(E.ai_model); free(E.ai_api_key);
		E.ai_endpoint = ep0; E.ai_model = m0; E.ai_api_key = k0; E.ai_tools_enabled = t0;
	}
	/* GitHub Models moved to models.github.ai: the old azure host is gone (NXDOMAIN 12-20),
	   so every GitHub Models request failed, a login saved with it included */
	{
		aiData d;
		memset(&d, 0, sizeof(d));
		pthread_mutex_init(&d.lock, NULL);
		d.system_prompt = strdup("s");
		aiPushMessage(&d, "user", "hi");
		char *ep0 = E.ai_endpoint, *m0 = E.ai_model, *k0 = E.ai_api_key, *o0 = E.ai_oauth_provider;
		int t0 = E.ai_tools_enabled;
		E.ai_provider_type = AI_PROVIDER_OPENAI; E.ai_tools_enabled = 0;
		E.ai_model = strdup("openai/gpt-4.1-mini"); E.ai_api_key = strdup("gho_FAKE_test");
		E.ai_oauth_provider = strdup("github-models");
		const char *def = hkProviderDefaultEndpoint("github-models");
		ck(def && !strcmp(def, "https://models.github.ai/inference"), "github models: its endpoint is models.github.ai");
		static const char *const eps[] = { "https://models.github.ai/inference", "https://models.inference.ai.azure.com" };
		for (int i = 0; i < 2; i++) {
			E.ai_endpoint = strdup(eps[i]);
			hkReqParts rp;
			ck(aiBuildRequest(&d, AI_PROVIDER_OPENAI, &rp) == 0, "a github models request builds");
			ck(rp.url && !strcmp(rp.url, "https://models.github.ai/inference/chat/completions"),
			   i ? "github models: a login saved with the old host goes to the new one"
			     : "github models: chat goes to /inference/chat/completions");
			free(rp.url); free(rp.headers); free(rp.body);
			char url[1024], hdr[1024];
			ck(hkModelListReq(url, sizeof url, hdr, sizeof hdr) == 0 && !strcmp(url, "https://models.github.ai/catalog/models"),
			   i ? "github models: and lists from the new catalog" : "github models: its list is the catalog");
			free(E.ai_endpoint);
		}
		char out[8][96];
		int n = hkParseModelList("[{\"id\":\"openai/gpt-4.1\",\"name\":\"OpenAI GPT-4.1\",\"publisher\":\"OpenAI\"},"
		                         "{\"id\":\"openai/text-embedding-3-small\"},{\"id\":\"meta/llama-4\"}]", out, 8);
		ck(n == 2 && !strcmp(out[0], "openai/gpt-4.1") && !strcmp(out[1], "meta/llama-4"),
		   "github models: the catalog's ids, publisher and all, embeddings left out");
		free(E.ai_model); free(E.ai_api_key); free(E.ai_oauth_provider);
		E.ai_endpoint = ep0; E.ai_model = m0; E.ai_api_key = k0; E.ai_oauth_provider = o0; E.ai_tools_enabled = t0;
	}

	/* 12-07: Claude through Nous: one Opus turn of 27 tool calls took 94% of a Nous Plus day.
	   A router caches only what is marked, and hako marked nothing on the OpenAI wire, so each
	   round paid the whole chat at full input price */
	{
		aiData d;
		memset(&d, 0, sizeof(d));
		pthread_mutex_init(&d.lock, NULL);
		d.system_prompt = strdup("sys");
		aiPushMessage(&d, "user", "one");
		aiPushMessage(&d, "assistant", "two");
		aiPushMessage(&d, "user", "three");
		aiPushMessage(&d, "assistant", "four");
		aiPushMessage(&d, "user", "five");
		char *ep0 = E.ai_endpoint, *m0 = E.ai_model, *k0 = E.ai_api_key;
		int t0 = E.ai_tools_enabled, c0 = E.ai_prompt_cache;
		E.ai_provider_type = AI_PROVIDER_OPENAI; E.ai_tools_enabled = 0; E.ai_prompt_cache = 1;
		E.ai_endpoint = strdup("https://inference-api.nousresearch.com"); E.ai_model = strdup("anthropic/claude-opus-5.5");
		E.ai_api_key = strdup("sk-FAKE-test");
		hkReqParts rp;
		ck(aiBuildRequest(&d, AI_PROVIDER_OPENAI, &rp) == 0, "router cache: a nous claude request builds");
		ck(rp.body && hkJsonSkip(rp.body, 0) && !*hkJsonSkip(rp.body, 0), "router cache: the marked request is valid JSON");
		ckstr(rp.body, "{\"role\":\"system\",\"content\":[{\"type\":\"text\",\"text\":\"sys\",\"cache_control\":{\"type\":\"ephemeral\"}}]}",
		      "router cache: the system prompt (and the tools before it) is marked");
		ckstr(rp.body, "\"text\":\"five\",\"cache_control\"", "router cache: the newest message is marked");
		ckstr(rp.body, "\"text\":\"three\",\"cache_control\"", "router cache: so are the two before it");
		cknot(rp.body, "\"text\":\"two\",\"cache_control\"", "router cache: four marks at most, Anthropic's limit");
		free(rp.url); free(rp.headers); free(rp.body);
		free(E.ai_model); E.ai_model = strdup("openai/gpt-6-luna");
		ck(aiBuildRequest(&d, AI_PROVIDER_OPENAI, &rp) == 0, "router cache: a nous gpt request builds");
		cknot(rp.body, "cache_control", "router cache: a model that is not Claude gets no marks");
		free(rp.url); free(rp.headers); free(rp.body);
		free(E.ai_model); E.ai_model = strdup("anthropic/claude-opus-5.5"); E.ai_prompt_cache = 0;
		ck(aiBuildRequest(&d, AI_PROVIDER_OPENAI, &rp) == 0, "router cache: a request with caching off builds");
		cknot(rp.body, "cache_control", "router cache: caching off (a host refused it) sends none");
		free(rp.url); free(rp.headers); free(rp.body);
		hkUpdateUsage(&d, "{\"usage\":{\"prompt_tokens\":100,\"completion_tokens\":5,"
		                  "\"prompt_tokens_details\":{\"cached_tokens\":80,\"cache_write_tokens\":20}}}");
		ck(d.total_cache_read == 80 && d.total_cache_write == 20, "router cache: :usage counts a router's cache reads and writes");
		free(E.ai_endpoint); free(E.ai_model); free(E.ai_api_key);
		E.ai_endpoint = ep0; E.ai_model = m0; E.ai_api_key = k0; E.ai_tools_enabled = t0; E.ai_prompt_cache = c0;
	}

	/* nous: a named openai-compat provider with its own default and a public catalog */
	char *saved_ep = E.ai_endpoint;
	E.ai_endpoint = NULL;
	hkApplyProviderAlias("nous");
	ck(E.ai_provider_type == AI_PROVIDER_OPENAI, "nous is openai-compatible");
	ck(E.ai_endpoint && !strcmp(E.ai_endpoint, "https://inference-api.nousresearch.com"), "nous endpoint");
	ck(!strcmp(hkProviderLabel(), "nous"), "the endpoint names nous");
	const char *dm = hkProviderDefaultModel(E.ai_provider_type);
	ck(dm && !strcmp(dm, "anthropic/claude-haiku-5.5"), "nous has its own default model, not gpt-4o-mini");
	ck(hkCatalogPublic(E.ai_endpoint), "nous lists models without a key");
	E.ai_oauth_provider = strdup("chatgpt"); E.ai_oauth_refresh = strdup("r");
	hkUsePastedKey("nous", "sk-test");
	ck(!E.ai_oauth_provider && !E.ai_oauth_refresh, "a pasted key drops an earlier sign-in");
	ck(!hkOAuthIs("chatgpt") && E.ai_api_key && !strcmp(E.ai_api_key, "sk-test"), "the nous key is the one sent");

	/* keys never reach curl's argv: headers go to a 0600 file */
	{
		char hp[64];
		char *rest = hkHeadersToFile("-H 'Authorization: Bearer sekrit' -H 'x-a: 1' --compressed", hp, sizeof hp);
		ck(rest && !strstr(rest, "sekrit") && strstr(rest, "-H @") && strstr(rest, "--compressed"), "headers leave the command line");
		struct stat hs;
		ck(hp[0] && stat(hp, &hs) == 0 && (hs.st_mode & 077) == 0, "the header file is private");
		char *body = hp[0] ? hkReadFileAll(hp, 4096) : NULL;
		ck(body && !strcmp(body, "Authorization: Bearer sekrit\nx-a: 1\n"), "one header per line, unquoted");
		free(body); free(rest);
		if (hp[0]) unlink(hp);
		hkHttpReq hr = { .method = "GET", .url = "https://x.test/v1/models", .headers = "-H 'x-api-key: sekrit'" };
		char bt[64], ht[64];
		char *cmd = hk_http_curl_cmd(&hr, bt, sizeof bt, ht, NULL);
		ck(cmd && !strstr(cmd, "sekrit"), "a provider request carries no key on argv");
		free(cmd);
		if (ht[0]) unlink(ht);
	}
	free(E.ai_endpoint);
	E.ai_endpoint = saved_ep;

	E.ai_provider_type = saved_p;
	E.ai_model = saved_m;
}

/* --- ask_user: the model can put a real choice in front of the user --- */
static void ask_user_tests(void) {
	char tmpl[] = "/tmp/hakoaskXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL ask mkdtemp\n"); fails++; return; }
	char cmd[512];
	if (chdir(dir)) {}

	/* not a tty here, so it announces and takes the first option rather than
	   hanging a scripted run */
	char *r = hkExecTool("ask_user",
		"{\"question\":\"Which approach?\",\"options\":\"1. rewrite it\\n2. patch it\"}");
	ckstr(r, "rewrite it", "numbering is stripped from the option text");
	/* with no tty nobody chose, and the result must not pretend otherwise */
	ckstr(r, "defaulted", "a headless run reports a default, not a choice");
	cknot(r, "the user chose", "it never claims a choice that was not made");
	free(r);

	/* alias other agents use */
	r = hkExecTool("AskUserQuestion",
		"{\"question\":\"Pick\",\"options\":\"- alpha\\n- beta\"}");
	ckstr(r, "alpha", "alias resolves and bullets are stripped");
	free(r);

	/* one option is not a choice */
	r = hkExecTool("ask_user", "{\"question\":\"Only one?\",\"options\":\"just this\"}");
	ckstr(r, "at least two options", "a single option is refused");
	free(r);

	r = hkExecTool("ask_user", "{\"options\":\"a\\nb\"}");
	ckstr(r, "a", "a missing question still works if options are given");
	free(r);

	r = hkExecTool("ask_user", "{}");
	ckstr(r, "error", "no question and no options is an error");
	free(r);

	/* it must be exempt from the approval gate: with no tty and no auto-approve,
	   every other tool is denied, and asking is the interaction itself */
	int saved = E.ai_auto_approve;
	E.ai_auto_approve = 0;
	r = hkExecTool("ask_user", "{\"question\":\"Q\",\"options\":\"x\\ny\"}");
	cknot(r, "denied", "ask_user is not blocked by the approval gate");
	free(r);
	E.ai_auto_approve = saved;

	/* the schema must advertise it in both wire formats */
	for (int fmt = 0; fmt < 2; fmt++) {
		char *sc = hkBuildToolsSchema(fmt);
		ckstr(sc, "\"ask_user\"", "ask_user is in the tool schema");
		free(sc);
	}

	if (chdir("/tmp") == 0) { snprintf(cmd, sizeof(cmd), "rm -rf %s", dir); if (system(cmd)) {} }
}

/* --- the bench suite loader --- */
static void bench_tests(void) {
	char tmpl[] = "/tmp/hakobenchXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL bench mkdtemp\n"); fails++; return; }
	char path[PATH_MAX], cmd[512];
	snprintf(path, sizeof(path), "%s/suite.jsonl", dir);

	FILE *f = fopen(path, "w");
	fputs("{\"id\":\"a\",\"prompt\":\"find hkWalk\",\"tool\":\"grep\",\"key\":\"pattern\",\"value\":\"hkWalk\"}\n", f);
	fputs("\n", f);                                   /* blank lines are skipped */
	fputs("# a comment line, also skipped\n", f);
	fputs("{\"id\":\"b\",\"prompt\":\"say hi\",\"tool\":\"\"}\n", f);
	/* a properly escaped quote inside the value: the file gets \" , not \\" .
	   The old fixture wrote \\" — an escaped BACKSLASH followed by the real
	   closing quote — and only parsed "correctly" because the scanner was
	   broken in the matching way. */
	fputs("{\"id\":\"c\",\"prompt\":\"line with \\\"quotes\\\" in it\",\"tool\":\"read_file\"}\n", f);
	fclose(f);

	hkBenchTask *t = NULL;
	int n = hkBenchLoad(path, &t);
	ck(n == 3, "loader skips blanks and comments");
	if (n == 3) {
		ck(!strcmp(t[0].id, "a"), "id parses");
		ck(!strcmp(t[0].want_tool, "grep"), "expected tool parses");
		ck(!strcmp(t[0].want_val, "hkWalk"), "expected value parses");
		ck(t[1].want_tool[0] == '\0', "a restraint task has no expected tool");
		ckstr(t[2].prompt, "quotes", "escaped prompt text is unescaped");
	}
	free(t);

	/* a file with nothing usable must report that, not pretend to run */
	snprintf(path, sizeof(path), "%s/empty.jsonl", dir);
	f = fopen(path, "w"); fputs("\n\n", f); fclose(f);
	t = NULL;
	ck(hkBenchLoad(path, &t) == 0, "an empty suite loads zero tasks");
	free(t);

	t = NULL;
	ck(hkBenchLoad("/nonexistent/suite.jsonl", &t) < 0, "a missing suite is an error");
	free(t);

	snprintf(cmd, sizeof(cmd), "rm -rf %s", dir);
	if (system(cmd)) {}
}

/* --- an untrusted project must not be told it has tools ---
   Anthropic only receives the tools schema when the project is trusted, but the
   prose tool prompt used to go out regardless. The model then believes it can
   read and edit files, emits tool syntax that nothing executes, and the user
   watches turns go by with no output — which is what a first session on a new
   machine looked like. */
/* --- images: a typed path becomes [image #N], and the request carries it per wire --- */
static int count_of(const char *hay, const char *needle) {
	int n = 0;
	for (const char *p = hay; p && (p = strstr(p, needle)); p += strlen(needle)) n++;
	return n;
}

#if defined(HAKO_RELAY) && !defined(_WIN32)
static int name_posted(const char *log, char *text, size_t cap, char *raw, size_t rcap) {
	uint8_t key[32], blob[256];
	char *got = slurp(log), *body = got ? strstr(got, "--data-binary\n") : NULL;
	int ok = body && strstr(got, "http://127.0.0.1:9/v1/name\n") && strstr(got, "Authorization: Bearer FAKE-token\n");
	*text = *raw = '\0';
	if (ok) {
		snprintf(raw, rcap, "%.*s", (int)strcspn(body + 14, "\n"), body + 14);
		size_t n = 0, bits = 0; unsigned acc = 0;
		for (char *c = raw; *c && n < sizeof blob; c++) {
			const char *abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_", *at = strchr(abc, *c);
			if (!at) return free(got), 0;
			acc = acc << 6 | (unsigned)(at - abc);
			if ((bits += 6) >= 8) { bits -= 8; blob[n++] = (uint8_t)(acc >> bits); }
		}
		hkNameKey(key, hr_k);
		ok = n > 40 && n - 40 < cap && crypto_aead_unlock((uint8_t *)text, blob + 24, key, blob, NULL, 0, blob + 40, n - 40) == 0;
		if (ok) text[n - 40] = '\0';
	}
	free(got);
	return ok;
}
#endif
static void device_name_tests(void) {
#if defined(HAKO_RELAY) && !defined(_WIN32)
	char dir[] = "/tmp/hakonameXXXXXX", f[64], log[64], text[200], raw[2][300], want[160], host[128];
	if (!mkdtemp(dir)) { ck(0, "computer's name: a folder for it"); return; }
	snprintf(f, sizeof f, "%s/curl", dir); snprintf(log, sizeof log, "%s/args", dir);
	FILE *c = fopen(f, "w");
	if (c) { fprintf(c, "#!/bin/sh\nprintf '%%s\\n' \"$@\" >'%s'\nprintf ok\n", log); fclose(c); }
	chmod(f, 0755);
	char *path = strdup(getenv("PATH") ? getenv("PATH") : "/usr/bin:/bin"), with[4200];
	snprintf(with, sizeof with, "%s:%.4000s", dir, path);
	setenv("PATH", with, 1);
	hkRelay was = hrm, was_f = hr;
	uint8_t k[32]; memcpy(k, hr_k, 32);
	memset(hr_k, 7, 32);
	snprintf(hrm.url, sizeof hrm.url, "http://127.0.0.1:9"); snprintf(hrm.token, sizeof hrm.token, "FAKE-token");
	snprintf(hr.url, sizeof hr.url, "http://127.0.0.1:9");   snprintf(hr.token, sizeof hr.token, "FAKE-token");

	if (gethostname(host, sizeof host)) host[0] = '\0';
	host[sizeof host - 1] = '\0'; host[strcspn(host, ".")] = '\0';
	snprintf(want, sizeof want, "computer:%.60s", *host ? host : "computer");
	hrPostComputer();
	ck(name_posted(log, text, sizeof text, raw[0], sizeof raw[0]) && !strcmp(text, want), "computer's name: the account's own entry says which computer it is");
	ck(!strstr(raw[0], "computer") && (!*host || !strstr(raw[0], host)), "computer's name: the relay sees none of it");
	hrPostComputer();
	ck(name_posted(log, text, sizeof text, raw[1], sizeof raw[1]) && strcmp(raw[0], raw[1]), "computer's name: sealed anew each time");
	remove(log);
	hrPostName();
	ck(name_posted(log, text, sizeof text, raw[1], sizeof raw[1]) && !strncmp(text, "code:", 5) && strchr(text, '\t'), "computer's name: a folder's entry stays as it was");
	char here[PATH_MAX] = "", deep[PATH_MAX], *said = E.session_name, *q;
	if (!getcwd(here, sizeof here)) here[0] = '\0';
	for (int i = 0, bad = 0; i < 4; i++) {
		snprintf(deep, sizeof deep, "%s/%.*s", dir, 120 + i, "xxx"
			"\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
			"\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9" "abcdefghijklmnopqrstuvwxyz0123456789ABCDEFGHIJ");
		E.session_name = i & 1 ? "a chat" : NULL;
		if (mkdir(deep, 0755) == 0 && chdir(deep) == 0) {
			hrPostName();
			bad |= !name_posted(log, text, sizeof text, raw[1], sizeof raw[1]) || !(q = strchr(text, '\t')) || ((unsigned char)q[1] & 0xC0) == 0x80;
			if (chdir(here)) {}
			rmdir(deep);
		} else bad = 1;
		if (i == 3) ck(!bad, "computer's name: a long folder's end starts at a whole letter");
	}
	E.session_name = said;
	memset(hr_k, 8, 32);
	ck(!name_posted(log, text, sizeof text, raw[1], sizeof raw[1]), "computer's name: another account's key does not open it");

	struct stat one = {0}, two = {0};
	char keyf[PATH_MAX + 16], sd[PATH_MAX];
	if (hkProjectStateDir(sd, sizeof sd) && hkFmtFits(keyf, sizeof keyf, "%s/remote", sd)) {
		int made = hrProjectKey(1) == 0 && stat(keyf, &one) == 0;
		remove(f);
		made = made && link(keyf, f) == 0 && hrProjectKey(1) == 0 && stat(keyf, &two) == 0;
		ck(made && one.st_ino != two.st_ino && (two.st_mode & 0777) == 0600, "remote: a folder's key is put in place whole, never written over");
		remove(keyf);
	}
	hrm = was; hr = was_f; memcpy(hr_k, k, 32);
	setenv("PATH", path, 1); free(path);
	remove(log); remove(f); rmdir(dir);
#endif
}

static void held_tests(void) {
	aiData d; clInitAI(&d);
	hkGenSessionId(); hkHandleSlash(&d, ":name first chat"); hkHandleSlash(&d, ":color red");
	const char *nm = E.session_name, *co = E.session_color, *id = E.session_id;
	char was[32]; snprintf(was, sizeof was, "%s", id ? id : "");
	hkHandleSlash(&d, ":name another"); hkHandleSlash(&d, ":color blue"); hkGenSessionId();
	char *over[24];
	for (int i = 0; i < 24; i++) if ((over[i] = malloc(8 + (size_t)i / 8 * 8))) memset(over[i], 'z', 8 + (size_t)i / 8 * 8);
	ck(nm && !strcmp(nm, "first chat") && co && !strcmp(co, "red") && id && !strcmp(id, was), "a name another thread is reading outlives its change");
	for (int i = 0; i < 24; i++) free(over[i]);
	ck(E.session_name && !strcmp(E.session_name, "another"), "and the new one is there");
	hkRcSet("x_held", "first value");
	const char *v = hkRcGet(HK_RC_CODE, "x_held");
	hkRcSet("x_held", "other value");
	ck(v && !strcmp(v, "first value") && !strcmp(hkRcGet(HK_RC_CODE, "x_held"), "other value"), "so does a setting");
	hsBuf b = {0};
	hsPutFmt(&b, "%0900d|%s", 7, "end");
	ck(b.len == 904 && !strcmp(b.buf + 900, "|end"), "a long value is put whole");
	free(b.buf);
	clCleanupAI(&d);
}

static void link_tests(void) {
	char tmpl[] = "/tmp/hakolnkXXXXXX", cwd[PATH_MAX], path[PATH_MAX], what[200];
	char *dir = mkdtemp(tmpl);
	if (!dir || !getcwd(cwd, sizeof cwd)) { printf("FAIL link mkdtemp\n"); fails++; return; }
	snprintf(path, sizeof path, "%s/src", dir); mkdir(path, 0755);
	snprintf(path, sizeof path, "%s/src/a b.c", dir); hk_fs_write(path, "x", 1, 0);
	snprintf(path, sizeof path, "%s/src/a.c", dir); hk_fs_write(path, "x", 1, 0);
	snprintf(path, sizeof path, "%s/caf\xC3\xA9.png", dir); hk_fs_write(path, "x", 1, 0);
	if (chdir(dir)) {}
	static const struct { const char *line, *at, *to; } T[] = {
		{ "see https://example.com/a?b=1&c=2.",        "https://example.com/a?b=1&c=2", "https://example.com/a?b=1&c=2" },
		{ "(https://en.wikipedia.org/wiki/C_(language))", "https://en.wikipedia.org/wiki/C_(language)", "/wiki/C_(language)" },
		{ "docs \x1b[2m(https://example.com/x)\x1b[0m",  "https://example.com/x", "https://example.com/x" },
		{ "url=https://example.com/x",                 "https://example.com/x", "https://example.com/x" },
		{ "https://example.com/caf\xC3\xA9",            "https://example.com/caf\xC3\xA9", "/caf%C3%A9" },
		{ "wrote src/a.c, done",                       "src/a.c", "/src/a.c" },
		{ "at src/a.c:12:3: error",                    "src/a.c:12:3", "/src/a.c" },
		{ "\x1b[36m./src/a.c\x1b[0m",                  "./src/a.c", "/src/a.c" },
		{ "caf\xC3\xA9.png is there",                   "caf\xC3\xA9.png", "/caf%C3%A9.png" },
		{ "src/gone.c and src/ and 1.5 and/or e.g.",   "", "" },
		{ "http:// https:// file:///etc/passwd",       "", "" },
	};
	for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
		clLink l[CL_LINKS];
		int n = clFindLinks(T[i].line, l, CL_LINKS);
		snprintf(what, sizeof what, "link: %.80s", T[i].line);
		if (!*T[i].at) { ck(n == 0, what); }
		else {
			size_t al = strlen(T[i].at), tl = strlen(T[i].to);
			ck(n == 1 && (size_t)(l[0].end - l[0].at) == al && !strncmp(l[0].at, T[i].at, al)
			   && strlen(l[0].to) >= tl && !strcmp(l[0].to + strlen(l[0].to) - tl, T[i].to), what);
		}
		for (int k = 0; k < n; k++) free(l[k].to);
	}
	static const struct { const char *force, *prog, *term, *ver; int want; } W[] = {
		{ NULL, "rex", "xterm-rex", NULL, 1 }, { NULL, NULL, "xterm-256color", NULL, 0 }, { NULL, "Apple_Terminal", "xterm-256color", NULL, 0 },
		{ NULL, "tmux", "tmux-256color", "3.5a", 1 }, { NULL, "tmux", "tmux-256color", "3.2", 0 }, { "1", NULL, "dumb", NULL, 1 }, { "0", "rex", "xterm-rex", NULL, 0 },
	};
	static const char *const V[] = { "HAKO_LINKS", "TERM_PROGRAM", "TERM", "TERM_PROGRAM_VERSION", "TMUX", "VTE_VERSION", "WT_SESSION", "KONSOLE_VERSION" };
	char *was[8];
	for (int i = 0; i < 8; i++) { const char *v = getenv(V[i]); was[i] = v ? strdup(v) : NULL; }
	for (size_t i = 0; i < sizeof W / sizeof *W; i++) {
		const char *v[4] = { W[i].force, W[i].prog, W[i].term, W[i].ver };
		for (int k = 0; k < 8; k++) if (k < 4 && v[k]) setenv(V[k], v[k], 1); else unsetenv(V[k]);
		snprintf(what, sizeof what, "links in %s, %s%s", W[i].prog ? W[i].prog : "no name", W[i].term, W[i].force ? ", forced" : "");
		ck(hkLinksWanted() == W[i].want, what);
	}
	for (int i = 0; i < 8; i++) { if (was[i]) setenv(V[i], was[i], 1); else unsetenv(V[i]); free(was[i]); }
	if (chdir(cwd)) {}
	snprintf(what, sizeof what, "rm -rf %s", dir);
	if (system(what)) {}
}

static void image_tests(void) {
	char tmpl[] = "/tmp/hakoimgXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL image mkdtemp\n"); fails++; return; }
	char path[PATH_MAX], line[PATH_MAX * 2], cwd[PATH_MAX];
	if (!getcwd(cwd, sizeof cwd)) snprintf(cwd, sizeof cwd, "/tmp");
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	char *keep_sid = E.session_id, *keep_oauth = E.ai_oauth_provider;
	int keep_prov = E.ai_provider_type;
	setenv("HOME", dir, 1);
	snprintf(path, sizeof path, "%s/proj", dir); mkdir(path, 0755);
	if (chdir(path)) {}
	E.session_id = "imgtest";
	E.ai_oauth_provider = NULL;

	static const char png[] = "\x89PNG\r\n\x1a\n" "pixels";
	static const char jpg[] = "\xff\xd8\xff\xe0" "jfif";
	snprintf(path, sizeof path, "%s/shots", dir); mkdir(path, 0755);
	snprintf(path, sizeof path, "%s/shots/a b.png", dir); hk_fs_write(path, png, sizeof png - 1, 0);
	snprintf(path, sizeof path, "%s/shots/c.jpg", dir);   hk_fs_write(path, jpg, sizeof jpg - 1, 0);
	snprintf(path, sizeof path, "%s/shots/not.png", dir); hk_fs_write(path, "text", 4, 0);

	ck(hkImageKind((const unsigned char *)png, sizeof png - 1) == 0, "png bytes are a png");
	ck(hkImageKind((const unsigned char *)jpg, sizeof jpg - 1) == 1, "jpeg bytes are a jpeg");
	ck(hkImageKind((const unsigned char *)"RIFF0000WEBP", 12) == 3, "webp bytes are a webp");
	ck(hkImageKind((const unsigned char *)"text", 4) < 0, "text is not an image");

	aiData d;
	memset(&d, 0, sizeof(d));
	pthread_mutex_init(&d.lock, NULL);

	/* a dragged file: the terminal escapes its spaces */
	snprintf(line, sizeof line, "look at %s/shots/a\\ b.png now", dir);
	char *r = hkImagesFromLine(&d, line);
	ck(r && !strcmp(r, "look at [image #1] now"), "a dragged image path becomes [image #1]");
	free(r);
	ck(hkImageFind(1, path, sizeof path) == 0 && strstr(path, "/.hako/projects/") && strstr(path, "/images/imgtest-1.png"),
	   "the image is kept in the project's images dir, by session and number");
	snprintf(line, sizeof line, "compare '%s/shots/a b.png' and %s/shots/c.jpg.", dir, dir);
	r = hkImagesFromLine(&d, line);
	ck(r && !strcmp(r, "compare [image #2] and [image #3]."), "a quoted path and one before a full stop both attach");
	free(r);
	ck(hkImageFind(3, path, sizeof path) == 1, "a jpeg keeps its kind");
	snprintf(line, sizeof line, "fix %s/shots/missing.png and size.png and @nothing", dir);
	ck(hkImagesFromLine(&d, line) == NULL, "a missing file, a bare name and a stray @ change nothing");
	snprintf(line, sizeof line, "x=%s/shots/a\\ b.png", dir);
	ck(hkImagesFromLine(&d, line) == NULL, "a path glued to other text is not a path");

	/* the request: each wire's own image block, the words kept */
	aiPushMessage(&d, "user", "what is [image #1]?");
	char *b64 = clB64Encode((const unsigned char *)png, sizeof png - 1);
	E.ai_provider_type = AI_PROVIDER_ANTHROPIC;
	char *j = aiBuildMessagesJson(&d, 0, 0);
	ckstr(j, "{\"type\":\"text\",\"text\":\"what is [image #1]?\"},{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\"image/png\",\"data\":\"", "anthropic gets a base64 image block after the words");
	ckstr(j, b64, "and the bytes are the image's");
	free(j);
	E.ai_provider_type = AI_PROVIDER_OPENAI;
	j = aiBuildMessagesJson(&d, 0, 0);
	ckstr(j, "{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:image/png;base64,", "openai-compatible gets an image_url data url");
	free(j);
	E.ai_oauth_provider = "chatgpt";
	j = aiBuildMessagesJson(&d, 0, 0);
	ckstr(j, "{\"type\":\"input_text\",\"text\":\"what is [image #1]?\"},{\"type\":\"input_image\",\"image_url\":\"data:image/png;base64,", "a ChatGPT sign-in gets input_image");
	free(j);
	E.ai_oauth_provider = NULL;
	E.ai_provider_type = AI_PROVIDER_OLLAMA;
	j = aiBuildMessagesJson(&d, 0, 0);
	ckstr(j, "\"content\":\"what is [image #1]?\",\"images\":[\"", "ollama gets an images array");
	free(j);
	E.ai_provider_type = AI_PROVIDER_MITHRAEUM;
	j = aiBuildMessagesJson(&d, 0, 0);
	ckstr(j, "\"content\":\"what is [image #1]?\"}", "the local engine gets the words only");
	cknot(j, b64, "and no image bytes");
	free(j);

	{
		aiData p;
		char *tb = clB64Encode((const unsigned char *)png, sizeof png - 1), resp[600], rd[PATH_MAX * 2], *got;
		int auto_was = E.ai_auto_approve;
		memset(&p, 0, sizeof p); clInitAI(&p);
		E.ai_auto_approve = 1;
		hkGrantProjectTrust();
		snprintf(resp, sizeof resp, "{\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"the page\"},{\"type\":\"image\",\"mimeType\":\"image/png\",\"data\":\"%s\"}]}}", tb);
		snprintf(path, sizeof path, "%s/proj/pic.png", dir); hk_fs_write(path, png, sizeof png - 1, 0);
		snprintf(rd, sizeof rd, "{\"path\":\"pic.png\"}");
		E.ai_provider_type = AI_PROVIDER_ANTHROPIC;
		got = hkMcpText(resp);
		ckstr(got, "the page\n[image #", "a tool's picture is kept, beside its words");
		ckstr(got, "(image/png", "and named by its kind");
		free(got);
		hkPicturesPush(&p);
		ck(p.message_count == 1 && !strcmp(p.messages[0].role, "user") && hkImageRefs(p.messages[0].content) == 1, "it follows the answers, in a message of its own");
		j = aiBuildMessagesJson(&p, 0, 0);
		ckstr(j, tb, "and the model gets its bytes");
		free(j);
		hkPicturesPush(&p);
		ck(p.message_count == 1, "once");
		got = hkExecTool("read_file", rd);
		ckstr(got, "[image #", "read_file on a picture shows it");
		free(got);
		aiFreeMessages(&p);
		char **seen = NULL; int seen_n = 0, seen_cap = 0;
		hkRunOneTool(&p, "read_file", rd, &seen, &seen_n, &seen_cap, NULL);
		j = aiBuildMessagesJson(&p, 0, 0);
		ck(count_of(j, tb) == 1, "with calls written as text the picture goes with the answer itself");
		free(j);
		E.ai_model = "blind-1"; snprintf(hk_blind, sizeof hk_blind, "blind-1");
		got = hkMcpText(resp);
		ckstr(got, "Only its text can be read here", "a model that takes words only is told so");
		free(got);
		*hk_blind = '\0'; E.ai_model = NULL;
		int tried = 0;
		E.ai_model = "blind-2";
		ck(hkAskAgain(&p, "{\"error\":{\"message\":\"this model does not support image input\"}}", &tried) == 1 && !hkImageWire(), "one that refuses pictures is asked again with the words");
		ck(!hkAskAgain(&p, "{\"error\":{\"message\":\"this model does not support image input\"}}", &tried), "once");
		*hk_blind = '\0'; E.ai_model = NULL; *hk_pics = '\0';
		E.ai_auto_approve = auto_was;
		free(tb);
	}

	/* only the newest few ride along on every request */
	E.ai_provider_type = AI_PROVIDER_ANTHROPIC;
	for (int i = 0; i < 9; i++) aiPushMessage(&d, "user", "again [image #1]");
	j = aiBuildMessagesJson(&d, 0, 0);
	ck(count_of(j, "\"type\":\"image\"") == HK_IMAGE_KEEP, "only the newest HK_IMAGE_KEEP images are sent");
	free(j);
	free(b64);

	E.session_id = keep_sid;
	E.ai_oauth_provider = keep_oauth;
	E.ai_provider_type = keep_prov;
	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	if (chdir(cwd)) {}
	snprintf(line, sizeof line, "rm -rf '%s'", dir);
	if (system(line)) {}
}

static void trust_prompt_tests(void) {
	char tmpl[] = "/tmp/hakotrustXXXXXX";
	char *dir = mkdtemp(tmpl);
	if (!dir) { printf("FAIL trust mkdtemp\n"); fails++; return; }
	char cmd[512];
	char *keep = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	setenv("HOME", dir, 1);
	if (chdir(dir)) {}

	int saved_tools = E.ai_tools_enabled;
	E.ai_tools_enabled = 1;

	aiData d;
	memset(&d, 0, sizeof(d));
	pthread_mutex_init(&d.lock, NULL);

	/* untrusted: say so, and do not list a toolbox */
	ck(hkProjectTrusted() == 0, "a fresh directory is not trusted");
	hkLoadSkills(&d);
	ckstr(d.system_prompt, "NO tools in this session", "an untrusted project says tools are unavailable");
	ckstr(d.system_prompt, ":trust", "it names the command that fixes it");
	cknot(d.system_prompt, "<tool name=", "it does not teach tool syntax that cannot run");
	ckstr(d.system_prompt, "terminal where hako runs", "and says where, since a phone cannot run it");

	/* trusted mid-session: the built prompt is kept, so the grant itself must
	   mark it stale (`:trust` and the startup prompt never did, and the model
	   asked for :trust all session) */
	hkGrantProjectTrust();
	ck(hkProjectTrusted() == 1, "trust is granted");
	E.ai_toolmode = 1;                       /* force the prose prompt */
	hkLoadSkills(&d);                        /* what the next turn does */
	cknot(d.system_prompt, "NO tools in this session", "a trusted project drops the warning");
	ckstr(d.system_prompt, "<tool name=", "and teaches the tool syntax again");
	free(d.system_prompt);

	E.ai_toolmode = 0;
	E.ai_tools_enabled = saved_tools;
	pthread_mutex_destroy(&d.lock);
	if (keep) { setenv("HOME", keep, 1); free(keep); } else unsetenv("HOME");
	if (chdir("/tmp") == 0) { snprintf(cmd, sizeof(cmd), "rm -rf %s", dir); if (system(cmd)) {} }
}

/* A tool result may take a quarter of the context window, and no more. */
static void fit_tests(void) {
	int saved = E.ai_provider_type;
	E.ai_provider_type = AI_PROVIDER_MITHRAEUM;
	setenv("HAKO_CTX", "4096", 1);
	ck(hkContextWindow() == 4096, "the local window is what the engine is started with (HAKO_CTX)");
	char *small = strdup("short result");
	ck(hkFitToolResult(small) == small, "a small result passes through untouched");
	free(small);
	size_t n = 20000;
	char *big = malloc(n + 1);
	for (size_t i = 0; i + 1 < n; i += 2) { big[i] = (char)0xC3; big[i + 1] = (char)0xA9; }   /* é é é ... */
	big[n] = '\0';
	char *fit = hkFitToolResult(big);
	const char *cut = strstr(fit, "\n[... cut");
	ck(cut != NULL, "a 20 KB result is cut, and says so");
	ck(cut && cut - fit <= 4096, "to a quarter of a 4K-token window");
	ck(cut && ((cut - fit) % 2) == 0, "on a character boundary, not inside one");
	ck(strstr(fit, "Narrow it down") != NULL, "and tells the model how to see the rest");
	free(fit);
	unsetenv("HAKO_CTX");
	E.ai_provider_type = saved;

	/* a prose call cut at its stop sequence gets its closing tag back */
	char *c = hkNormalizeToolDialect("Let me look.\n<tool name=\"list_dir\">\n{\"path\": \".\"}\n");
	ck(c && strstr(c, "</tool>"), "a call stopped at </tool> is closed again");
	ck(c && hkHasToolBlock(c), "and is seen as a tool call");
	free(c);
	c = hkNormalizeToolDialect("<tool name=\"list_dir\">\n{\"path\": \".\"}\n</tool>\n");
	ck(!c || strstr(strstr(c, "</tool>") + 1, "</tool>") == NULL, "a closed call is not closed twice");
	free(c);
	c = hkNormalizeToolDialect("I'll read it. <tool name=\"read_file\">{\"path\":\"a.py\"}<|tool|>");
	ck(c && !strstr(c, "<|tool|>") && strstr(c, "<tool name=\"read_file\">{\"path\":\"a.py\"}</tool>")
	   && !strstr(strstr(c, "</tool>") + 1, "</tool>"), "a call GPT closed with <|tool|> is closed with </tool>, once");
	ck(c && hkHasToolBlock(c), "and runs as a tool call");
	free(c);
	c = hkNormalizeToolDialect("<tool name=\"list_dir\">{\"path\":\".\"}<|/tool|>");
	ck(c && strstr(c, "{\"path\":\".\"}</tool>"), "<|/tool|> too");
	free(c);
	c = hkNormalizeToolDialect("I can use <tool name=\"x\"> tags in prose");
	ck(!c || !strstr(c, "</tool>"), "prose that names the tag without a call is left alone");
	free(c);
}

/* --- crypto: monocypher against RFC vectors, noise against cacophony --- */
static size_t unhex(uint8_t *out, const char *h) {
	size_t n = 0;
	for (; h[0] && h[1]; h += 2) { unsigned v; sscanf(h, "%2x", &v); out[n++] = (uint8_t)v; }
	return n;
}
static int eqhex(const uint8_t *b, size_t n, const char *h) {
	uint8_t w[512];
	return unhex(w, h) == n && memcmp(w, b, n) == 0;
}

typedef struct { const char *payload, *cipher; } hkTvMsg;
typedef struct { const char *pattern, *prologue, *is, *ie, *rs, *re, *hash; int nmsg; hkTvMsg m[8]; const char *psk; } hkTv;
static const hkTv noise_vectors[] = {
	{ "XX", "4a6f686e2047616c74", "e61ef9919cde45dd5f82166404bd08e38bceb5dfdfded0a34c8df7ed542214d1", "893e28b9dc6ca8d611ab664754b8ceb7bac5117349a4439a6b0569da977c464a", "4a3acbfdb163dec651dfa3194dece676d437029c62a408b4c5ea9114246e4893", "bbdb4cdbd309f1a1f2e1456967fe288cadd6f712d65dc7b7793d5e63da6b375b", "8cf47d7b3cb5804c0109d48e8bcdbee2cbb65687d8ea2c92994ca361fb86151ad93627b98936cbb32de56e8abb21def3925011ac3e35db9cbeea73ab9a4392c2", 6, {
		{ "4c756477696720766f6e204d69736573", "ca35def5ae56cec33dc2036731ab14896bc4c75dbb07a61f879f8e3afa4c79444c756477696720766f6e204d69736573" },
		{ "4d757272617920526f746862617264", "95ebc60d2b1fa672c1f46a8aa265ef51bfe38e7ccb39ec5be34069f1448088430505b6745ce64a5f33f0e8e3b83f11ce8802bca507f4f2d8b564dbe277e1966116e132faa2dfd70b8b077b9f94b913df5056ae1319469b824a98d54bbaa82c325595587064f978c4b6d104f7596e6f" },
		{ "462e20412e20486179656b", "99579e1c1ee15e422a57ddd6b16d37087b17558e8369c18991b4b2ca3a824abf904cdcf5458b5431a75af034ca9e9b982de039eaaf156775e2d580cd4e5ebae89c3f8cb2594b556d8a8169" },
		{ "4361726c204d656e676572", "fc56eea290b3f3a21aac0c70cd5787b5ee99be37d2f4d751329b55" },
		{ "4a65616e2d426170746973746520536179", "bb31c9da10d5639a4cdb88a12f5c61de41bbc7df09bf75d94f8184fe4157f5c68f" },
		{ "457567656e2042f6686d20766f6e2042617765726b", "f6199cadb152fb27f82be0a0891ec76a33598ae92a46cab2fb5a8ed5bf48b7f267f8370af7" } }, NULL },
	{ "XXpsk3", "4a6f686e2047616c74", "e61ef9919cde45dd5f82166404bd08e38bceb5dfdfded0a34c8df7ed542214d1", "893e28b9dc6ca8d611ab664754b8ceb7bac5117349a4439a6b0569da977c464a", "4a3acbfdb163dec651dfa3194dece676d437029c62a408b4c5ea9114246e4893", "bbdb4cdbd309f1a1f2e1456967fe288cadd6f712d65dc7b7793d5e63da6b375b", "46b5997dfa51492ae9be5b611748455e83aebdbc2ea3c47d264ec6dd408cc076e962ff056890c60398fe3e7a430bbe057f34383a84df9ff99391266dcfd638b0", 6, {
		{ "4c756477696720766f6e204d69736573", "ca35def5ae56cec33dc2036731ab14896bc4c75dbb07a61f879f8e3afa4c79440aa831d1e3bbd16bd7ffda87e9f7b6eeca2510006499a573ac27af3392ed1b69" },
		{ "4d757272617920526f746862617264", "95ebc60d2b1fa672c1f46a8aa265ef51bfe38e7ccb39ec5be34069f14480884381a78489d56c9e2ac962826f25684980b25244dbfd505b7d903a94d4f4fd84004a1c7fbe94d686bc4c1f67259364f6f2a41cb40bf5198b9b3975be2cdd49d3e065a554e12c477d82029fabc6555bc1" },
		{ "462e20412e20486179656b", "291dfeff6eff386e29adb0bdbd5a1ae9e09de4449c8695d109adcb63e80e489555792a3e9150eff75d6d45571f824ed231173cb66e31e7da914241f86d0cbb678335ffe768a7445d2f5bc1" },
		{ "4361726c204d656e676572", "6579dd60eb5e6a8b29dd60004289f5d3c2f69fcdbf683a869f59a8" },
		{ "4a65616e2d426170746973746520536179", "24715fd39c3c7606e81b26e69e47b54d043d9d87c512f9417bae51ab48ebb17722" },
		{ "457567656e2042f6686d20766f6e2042617765726b", "e49194a013d873712318643acbf0e3851086326bb168c500a766439ff543a7a1e2deb3215c" } },
		"54686973206973206d7920417573747269616e20706572737065637469766521" },
};


static void noise_vector(const hkTv *tv) {
	hkNoise I, R;
	uint8_t pro[64], buf[1024], pl[1024];
	char what[96];
	memset(&I, 0, sizeof I); memset(&R, 0, sizeof R);
	size_t pn = unhex(pro, tv->prologue);
	unhex(I.s, tv->is); I.has_s = 1; unhex(I.e, tv->ie); I.has_e = 1;
	unhex(R.s, tv->rs); R.has_s = 1; unhex(R.e, tv->re); R.has_e = 1;
	if (tv->psk) { unhex(I.psk, tv->psk); unhex(R.psk, tv->psk); I.has_psk = R.has_psk = 1; }
	ck(hkNoiseInit(&I, tv->pattern, 1, pro, pn) == 0 && hkNoiseInit(&R, tv->pattern, 0, pro, pn) == 0, "noise init");
	hkNoiseCipher itx, irx, rtx, rrx;
	int split = 0;
	for (int i = 0; i < tv->nmsg; i++) {
		hkNoise *snd = (i & 1) ? &R : &I, *rcv = (i & 1) ? &I : &R;
		size_t n = unhex(pl, tv->m[i].payload);
		long cl, got;
		if (!split) {
			cl = hkNoiseWrite(snd, pl, n, buf, sizeof buf);
			got = cl < 0 ? -1 : hkNoiseRead(rcv, buf, (size_t)cl, pl, sizeof pl);
		} else {
			cl = (long)n + 16;
			hkNoiseSeal((i & 1) ? &rtx : &itx, NULL, 0, pl, n, buf);
			got = hkNoiseOpen((i & 1) ? &irx : &rrx, NULL, 0, buf, (size_t)cl, pl);
		}
		snprintf(what, sizeof what, "noise %s message %d ciphertext", tv->pattern, i);
		ck(cl > 0 && eqhex(buf, (size_t)cl, tv->m[i].cipher), what);
		snprintf(what, sizeof what, "noise %s message %d payload", tv->pattern, i);
		ck(got == (long)n && eqhex(pl, n, tv->m[i].payload), what);
		if (!split && hkNoiseDone(&I) && hkNoiseDone(&R)) {
			snprintf(what, sizeof what, "noise %s handshake hash", tv->pattern);
			ck(eqhex(I.h, 64, tv->hash) && eqhex(R.h, 64, tv->hash), what);
			hkNoiseSplit(&I, &itx, &irx);
			hkNoiseSplit(&R, &rtx, &rrx);
			split = 1;
		}
	}
	snprintf(what, sizeof what, "noise %s completes", tv->pattern);
	ck(split, what);
}

/* A pasted code or key: whitespace from a wrapped, indented line is dropped,
   and only something token-shaped is taken off the clipboard. */
static void paste_tests(void) {
	char b[96];
	snprintf(b, sizeof b, "  abc123\n   def#456 \t\r\n");
	hkSqueezeSpace(b);
	ck(!strcmp(b, "abc123def#456"), "a wrapped, indented paste comes back as one code");
	ck(hkLooksLikeToken("sk-ant-FAKE-EXAMPLE-not-a-key", 29), "an API key is token-shaped");
	ck(hkLooksLikeToken("Xy12abcdefghij#state0123456789", 30), "a <code>#<state> is token-shaped");
	ck(!hkLooksLikeToken("https://example.com/abcdefghijkl", 32), "a link is not taken as a key");
	ck(!hkLooksLikeToken("two words, both long enough", 27), "a sentence is not taken as a key");
	ck(!hkLooksLikeToken("short", 5), "a short word is not taken as a key");
}

/* :remote pair's QR. Every version was decoded by zxing when this was written;
   here: what a reader looks for, and that the half-block lines the terminal
   prints carry exactly the modules. Then the seal its answer travels in. */
static void qr_tests(void) {
	static hkQr q;
	const char *url = "https://hako.mithraeum.studio/#pair=0123456789abcdef0123456789abcdef."
	                  "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
	char big[215];
	memset(big, 'x', 214);
	big[214] = '\0';
	ck(!hkQrEncode(&q, big), "qr: past version 10 is refused");
	ck(hkQrEncode(&q, "A") == 21, "qr: one byte is version 1");
	ck(q.m[0][0] && q.m[3][3] && !q.m[1][1] && q.m[0][20] && q.m[20][0] && !q.m[7][7], "qr: finder patterns");
	ck(q.m[13][8], "qr: the dark module");
	int ok = 1;
	for (int i = 8; i < 13; i++) ok &= q.m[6][i] == (i % 2 == 0) && q.m[i][6] == (i % 2 == 0);
	ck(ok, "qr: timing patterns");
	ck(hkQrEncode(&q, "https://hako.mithraeum.studio/#link="
	                  "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef."
	                  "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef") == 53, "qr: a link url is version 9");
	ck(hkQrEncode(&q, url) == 49, "qr: a pair url is version 8");
	{   /* the codes hako prints now: base64url, a 16-byte secret, a smaller QR */
		char u[512], *saved = getenv("HAKO_STUDIO_URL") ? strdup(getenv("HAKO_STUDIO_URL")) : NULL;
		uint8_t sec[32], key[32], pt[48], back[48], m[88];
		unsetenv("HAKO_STUDIO_URL");
		memset(sec, 0xaa, sizeof sec);
		ck(hrNewSecret(sec) && sec[0] | sec[1] | sec[2] | sec[15] && !(sec[16] | sec[24] | sec[31]), "link code: 16 random bytes, the rest of the slot zero");
		memset(key, 0xfb, sizeof key);
		int lk = hrKeyUrl(u, sizeof u, "link", key, 32, sec);
		ck(lk && strlen(u) == 102 && !strncmp(u, "https://hako.mithraeum.studio/#link=-_v7", 40)
		   && u[79] == '.' && !strpbrk(u + 36, "+/="), "link code: <pub>.<secret> in base64url, 102 characters");
		ck(hkQrEncode(&q, u) == 41, "link code: its QR is version 6, was 9");
		ck(hrKeyUrl(u, sizeof u, "pair", key, 16, sec) && strlen(u) == 81 && u[58] == '.', "pair code: <id>.<secret>, 81 characters");
		ck(hkQrEncode(&q, u) == 37, "pair code: its QR is version 5, was 8");
		ck(!hrKeyUrl(u, 90, "link", key, 32, sec), "link code: refused when it doesn't fit");
		ck(hrBindRefused("no\n") && hrBindRefused("no"), "bind: a refusal means another account holds the key");
		ck(!hrBindRefused("ok\n") && !hrBindRefused("full\n") && !hrBindRefused("slow down\n") && !hrBindRefused("") && !hrBindRefused(NULL)
		   && !hrBindRefused("not found\n") && !hrBindRefused("<html>502</html>"), "bind: nothing else throws this folder's key away");
		for (int i = 0; i < 48; i++) pt[i] = (uint8_t)i;
		ck(!hkLinkSeal(m, sec, pt) && !hkLinkOpen(back, sec, m) && !memcmp(back, pt, 48), "link code: the short secret seals and opens K");
		sec[17] = 1;
		ck(hkLinkOpen(back, sec, m), "link code: the slot past the secret is part of the key");
		if (saved) { setenv("HAKO_STUDIO_URL", saved, 1); free(saved); }
		hkQrEncode(&q, url);                 /* the checks below read the pair url's modules */
	}
	if (!G_AI.history) clInitAI(&G_AI);       /* the lines land in the history, as on screen */
	aiClearHistory(&G_AI);
	ck(hkQrShow(&G_AI, url), "qr: shows");
	int lines = G_AI.history_count;
	ok = lines == (q.n + 8 + 1) / 2;
	for (int l = 0; l < lines && ok; l++) {
		const unsigned char *c = (const unsigned char *)G_AI.history[l];
		int x = -4, y = -4 + 2 * l;
		while (*c && ok) {
			if (*c == 27) { while (*c && *c != 'm') c++; if (*c) c++; continue; }
			int top = 0, bot = 0;
			if (*c == ' ') c++;
			else if (c[0] == 0xe2 && c[1] == 0x96) { top = c[2] == 0x88 || c[2] == 0x80; bot = c[2] == 0x88 || c[2] == 0x84; c += 3; }
			else { ok = 0; break; }
			int wt = x >= 0 && x < q.n && y >= 0 && y < q.n && q.m[y][x];
			int wb = x >= 0 && x < q.n && y + 1 >= 0 && y + 1 < q.n && q.m[y + 1][x];
			ok &= top == wt && bot == wb;
			x++;
		}
		ok &= x == q.n + 4;
	}
	ck(ok, "qr: the terminal lines carry the modules, quiet zone included");
	aiClearHistory(&G_AI);
	cl_cols_pinned = q.n + 7;
	ck(!hkQrShow(&G_AI, url) && G_AI.history_count == 0, "qr: a terminal too narrow for it gets no half code");
	cl_cols_pinned = 0;
	{   /* a link longer than the line, indented: it wraps inside the word, not after the indent */
		cl_cols_pinned = 40;
		int keep_color = E.color_enabled;
		E.color_enabled = 0;
		FILE *cap = tmpfile();
		int out = dup(STDOUT_FILENO);
		fflush(stdout);
		dup2(fileno(cap), STDOUT_FILENO);
		clPutWrapped2("", "> ", "  ", "  https://hako.example/#link=0123456789abcdef0123456789abcdef0123456789");
		fflush(stdout);
		dup2(out, STDOUT_FILENO);
		close(out);
		char got[512] = "";
		rewind(cap);
		size_t gn = fread(got, 1, sizeof got - 1, cap);
		got[gn] = '\0';
		fclose(cap);
		E.color_enabled = keep_color;
		cl_cols_pinned = 0;
		ck(!strncmp(got, ">   https://", 12), "wrap: an indented word too long for the line starts on the first row, no empty row above it");
	}
	const char *ssh = getenv("SSH_TTY");
	char keep[256];
	snprintf(keep, sizeof keep, "%s", ssh ? ssh : "");
	setenv("SSH_TTY", "/dev/pts/0", 1);
	ck(!hkHasDesktop(), "open url: not over ssh (the page would open on the far screen)");
	if (ssh) setenv("SSH_TTY", keep, 1); else unsetenv("SSH_TTY");
	uint8_t sec[32], pt[48], m[88], back[48];
	for (int i = 0; i < 32; i++) sec[i] = (uint8_t)i;
	for (int i = 0; i < 48; i++) pt[i] = (uint8_t)(200 - i);
	ck(!hkLinkSeal(m, sec, pt) && !hkLinkOpen(back, sec, m) && !memcmp(back, pt, 48), "link seal: opens with its secret");
	m[50] ^= 1;
	ck(hkLinkOpen(back, sec, m) != 0, "link seal: a changed byte is refused");
	m[50] ^= 1;
	sec[0] ^= 1;
	ck(hkLinkOpen(back, sec, m) != 0, "link seal: another secret is refused");
}

static void crypto_tests(void) {
	uint8_t a[32], u[32], out[64];
	/* RFC 7748 5.2 */
	unhex(a, "a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4");
	unhex(u, "e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c");
	crypto_x25519(out, a, u);
	ck(eqhex(out, 32, "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552"), "x25519 rfc7748");
	/* BLAKE2b-512("abc"), RFC 7693 appendix A */
	crypto_blake2b(out, 64, (const uint8_t *)"abc", 3);
	ck(eqhex(out, 64, "ba80a53f981c4d0d6a2797b69f12f6e94c212f14685ac4b74b12bb6fdbffa2d1"
	                  "7d87c5392aab792dc252d5de4533cc9518d38aa8dbf1925ab92386edd4009923"), "blake2b abc");
	/* RFC 8439 2.8.2 */
	{
		static const char pt[] = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip "
		                         "for the future, sunscreen would be it.";
		uint8_t key[32], nonce[12], ad[12], ct[sizeof pt], mac[16];
		unhex(key, "808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f");
		unhex(nonce, "070000004041424344454647");
		unhex(ad, "50515253c0c1c2c3c4c5c6c7");
		crypto_aead_ctx c;
		crypto_aead_init_ietf(&c, key, nonce);
		crypto_aead_write(&c, ct, mac, ad, 12, (const uint8_t *)pt, sizeof pt - 1);
		ck(eqhex(mac, 16, "1ae10b594f09e26a7e902ecbd0600691"), "chacha20-poly1305 rfc8439 tag");
		ck(eqhex(ct, 16, "d31a8d34648e60db7b86afbc53ef7ec2"), "chacha20-poly1305 rfc8439 ciphertext");
	}
	for (size_t i = 0; i < sizeof noise_vectors / sizeof noise_vectors[0]; i++) noise_vector(&noise_vectors[i]);

	/* a flipped bit anywhere is refused */
	{
		hkNoiseCipher c1 = { {1}, 0, 1 }, c2 = c1;
		uint8_t m[21], pl[5];
		hkNoiseSeal(&c1, NULL, 0, (const uint8_t *)"hello", 5, m);
		m[3] ^= 1;
		ck(hkNoiseOpen(&c2, NULL, 0, m, sizeof m, pl) < 0, "noise refuses a tampered message");
		ck(c2.n == 0, "and does not advance the nonce");
	}
	/* a low-order point as the peer's key fails the handshake */
	{
		hkNoise R;
		uint8_t m[64] = {0}, pl[64];
		memset(&R, 0, sizeof R);
		hkRandomBytes(R.s, 32); R.has_s = 1;
		hkNoiseInit(&R, "XX", 0, NULL, 0);
		ck(hkNoiseRead(&R, m, 32, pl, sizeof pl) == 0, "an all-zero ephemeral is read");
		ck(hkNoiseWrite(&R, NULL, 0, m, sizeof m) < 0, "and the DH with it is refused");
	}
	/* the link check: both ends agree, a different nonce changes the digits */
	{
		uint8_t h[64] = {7}, ni[32] = {1}, nr[32] = {2}, c1[32], c2[32];
		char d1[7], d2[7], d3[7];
		hkLinkDigits(d1, h, ni, nr); hkLinkDigits(d2, h, ni, nr);
		nr[0] = 3; hkLinkDigits(d3, h, ni, nr);
		ck(strlen(d1) == 6 && !strcmp(d1, d2), "link digits: six, and stable");
		ck(strcmp(d1, d3) != 0, "link digits change with the nonce");
		hkLinkCommit(c1, nr); nr[0] = 2; hkLinkCommit(c2, nr);
		ck(memcmp(c1, c2, 32) != 0, "link commit binds the nonce");
	}
}

/* --- relay: two devices through a running relay (make test-relay) --- */
static int relay_status(const char *url, const char *extra) {
	char cmd[512];
	snprintf(cmd, sizeof cmd, "curl -s -o /dev/null -w '%%{http_code}' %s '%s' 2>/dev/null", extra, url);
	FILE *fp = popen(cmd, "r");
	int code = 0;
	if (fp) { if (fscanf(fp, "%d", &code) != 1) code = 0; pclose(fp); }
	return code;
}

static long relay_recv_from(hkRelay *r, const char *want, uint8_t *buf, size_t cap) {
	char from[HR_ADDR];
	long n;
	while ((n = hkRelayRecv(r, from, buf, cap)) == -2) {}
	if (n >= 0 && strcmp(from, want)) return -3;
	return n;
}

static void relay_timeout(int sig) {
	(void)sig;
	static const char m[] = "FAIL relay: timed out waiting for a frame\n";
	if (write(1, m, sizeof m - 1) < 0) {}
	_exit(1);
}

/* XXpsk3 between I (on a) and R (on b), the psk from each side's K. Returns 1
   when both finish; the transport ciphers land in itx/irx, rtx/rrx. */
static int relay_session(hkRelay *a, hkRelay *b, const uint8_t ka[32], const uint8_t kb[32],
                         hkNoiseCipher *itx, hkNoiseCipher *irx, hkNoiseCipher *rtx, hkNoiseCipher *rrx) {
	static uint8_t m[4096], pl[4096];
	hkNoise I, R;
	memset(&I, 0, sizeof I); memset(&R, 0, sizeof R);
	memcpy(I.s, a->s, 32); I.has_s = 1; memcpy(R.s, b->s, 32); R.has_s = 1;
	hkSessionPsk(I.psk, ka); hkSessionPsk(R.psk, kb); I.has_psk = R.has_psk = 1;
	hkNoiseInit(&I, "XXpsk3", 1, (const uint8_t *)"hako session", 12);
	hkNoiseInit(&R, "XXpsk3", 0, (const uint8_t *)"hako session", 12);
	for (int i = 0; i < 3; i++) {
		hkRelay *from = (i & 1) ? b : a, *to = (i & 1) ? a : b;
		long n = hkNoiseWrite((i & 1) ? &R : &I, NULL, 0, m, sizeof m);
		if (n < 0 || hkRelaySend(from, to->id, m, (size_t)n)) return 0;
		n = relay_recv_from(to, from->id, m, sizeof m);
		if (n < 0 || hkNoiseRead((i & 1) ? &I : &R, m, (size_t)n, pl, sizeof pl) < 0) return 0;
	}
	if (!hkNoiseDone(&I) || !hkNoiseDone(&R) || memcmp(I.rs, b->s_pub, 32) || memcmp(R.rs, a->s_pub, 32)) return 0;
	hkNoiseSplit(&I, itx, irx); hkNoiseSplit(&R, rtx, rrx);
	return 1;
}

/* invite and log come from `make test-relay`: one invite code, and the --dev
   relay's log, where it prints the email code. */
static void relay_tests(const char *url, const char *invite, const char *log) {
	setvbuf(stdout, NULL, _IONBF, 0);
	signal(SIGPIPE, SIG_IGN);                     /* as hako's main does */
	signal(SIGALRM, relay_timeout);
	alarm(30);                                    /* a lost frame must fail, not hang */
	hkRelay A, B;
	memset(&A, 0, sizeof A); memset(&B, 0, sizeof B);
	snprintf(A.url, sizeof A.url, "%s", url); snprintf(B.url, sizeof B.url, "%s", url);
	hkRandomBytes(A.s, 32); hkRandomBytes(B.s, 32);
	ck(hkRelaySignIn(&A) == 0 && hkRelaySignIn(&B) == 0, "relay: both devices sign in");
	ck(strlen(A.id) == 32 && strcmp(A.id, B.id), "relay: ids are distinct hashes of the keys");
	ck(!A.acct[0] && !B.acct[0], "relay: neither is on an account yet");

	/* A is the page: signs in by email with the invite, then binds B (the computer) */
	char *r = hkRelayCall(&A, "/v1/email/start", "me@example.com");
	ck(r && !strcmp(r, "sent\n"), "relay: the page asks for an email code");
	free(r);
	char code[8] = "", line[256], body[96];
	FILE *lf = fopen(log, "r");
	while (lf && fgets(line, sizeof line, lf)) { const char *c = strstr(line, "sign-in code "); if (c) snprintf(code, sizeof code, "%.6s", c + 13); }
	if (lf) fclose(lf);
	snprintf(body, sizeof body, "%s %s", code, invite);
	r = hkRelayCall(&A, "/v1/email/verify", body);
	ck(r && strlen(r) == 21 && !strcmp(r + 16, " new\n"), "relay: code + invite make the account");
	free(r);
	char pubh[66];
	hkHexEnc(pubh, B.s_pub, 32);
	r = hkRelayCall(&A, "/v1/bind", pubh);
	ck(r && !strcmp(r, "ok\n"), "relay: the page binds the computer's key");
	free(r);
	ck(hkRelaySignIn(&A) == 0 && hkRelaySignIn(&B) == 0 && A.acct[0] && !strcmp(A.acct, B.acct),
	   "relay: both now sign in to the same account");
	ck(hkRelayOpen(&A) == 0 && hkRelayOpen(&B) == 0, "relay: streams open");
	usleep(400000);

	/* a session: XXpsk3, the psk from the account key */
	uint8_t K[32], K2[32], m[70000], pl[70000];
	long n;
	hkRandomBytes(K, 32);
	memcpy(K2, K, 32); K2[0] ^= 1;
	hkNoiseCipher itx, irx, rtx, rrx;
	/* the psk enters at message 3, so the wrong key fails there and nothing is left queued */
	ck(!relay_session(&A, &B, K, K2, &itx, &irx, &rtx, &rrx), "relay: a different account key cannot open a session");
	ck(relay_session(&A, &B, K, K, &itx, &irx, &rtx, &rrx), "relay: the same account key opens one, each side knows the other");

	/* a big frame both ways */
	for (size_t i = 0; i < 60000; i++) pl[i] = (uint8_t)(i * 7);
	hkNoiseSeal(&itx, NULL, 0, pl, 60000, m);
	hkRelaySend(&A, B.id, m, 60016);
	n = relay_recv_from(&B, A.id, m, sizeof m);
	ck(n == 60016 && hkNoiseOpen(&rrx, NULL, 0, m, 60016, pl) == 60000 && pl[59999] == (uint8_t)(59999 * 7),
	   "relay: a 60 KB frame crosses intact");

	/* the relay says when nobody is there */
	{
		char from[HR_ADDR];
		uint8_t z[1] = {0};
		hkRelaySend(&A, "0123456789abcdef0123456789abcdef", z, 1);
		ck(hkRelayRecv(&A, from, m, sizeof m) == -2 && !strcmp(from, "0123456789abcdef0123456789abcdef"),
		   "relay: a frame for an offline device comes back as offline");
	}

	/* the gates */
	char u[320];
	snprintf(u, sizeof u, "%s/v1/down", url);
	ck(relay_status(u, "--max-time 3") == 401, "relay: no token, no stream");
	ck(relay_status(u, "--max-time 3 -H 'Authorization: Bearer 00000000000000000000000000000000"
	                   "00000000000000000000000000000000'") == 401, "relay: a made-up token, no stream");
	{
		char pubh[66], body[128];
		hkHexEnc(pubh, A.s_pub, 32);
		snprintf(u, sizeof u, "%s/v1/auth/challenge", url);
		char *c = hkRelayPost(NULL, u, pubh);
		ck(c && strlen(c) >= 97, "relay: a challenge is issued");
		if (c && strlen(c) >= 97) {
			snprintf(body, sizeof body, "%.32s %064d", c, 0);
			snprintf(u, sizeof u, "%s/v1/auth/prove", url);
			char *t = hkRelayPost(NULL, u, body);
			ck(t && !strncmp(t, "no", 2), "relay: a wrong proof is refused");
			free(t);
			t = hkRelayPost(NULL, u, body);
			ck(t && !strncmp(t, "no", 2), "relay: and the challenge is spent");
			free(t);
		}
		free(c);
	}
	/* the desktop: :remote on over the relay. A plays the page (links it) and
	   then the phone (a session, one HTTP request through a stream). */
	{
		hkRelayClose(&B);
		char home[] = "/tmp/hakorelayhomeXXXXXX";
		if (mkdtemp(home)) {
			char hd[64];
			snprintf(hd, sizeof hd, "%s/.hako", home);
			mkdir(hd, 0700);
			setenv("HOME", home, 1);
		}
		setenv("HAKO_RELAY_URL", url, 1);
		setenv("HAKO_NO_BROWSER", "1", 1);
		clInitAI(&G_AI);                          /* as main does; the link prints into it */
		hsAttachSetPort(18797);
		ck(hsAttachOn() && hrStart(), "desktop: remote on starts the relay link");
		for (int i = 0; i < 50 && !hr_linking; i++) usleep(100000);
		ck(hr_linking && !hr_has_k, "desktop: not linked, so it shows the link page");
		hkHexEnc(pubh, hrm.s_pub, 32);
		r = hkRelayCall(&A, "/v1/bind", pubh);
		ck(r && !strcmp(r, "ok\n"), "desktop: the page binds it");
		free(r);
		uint8_t lk[32], pt[48], fr[1 + 88];
		crypto_blake2b_keyed(lk, 32, hr_secret, 32, (const uint8_t *)"hako link key", 13);
		memcpy(pt, K, 32); memcpy(pt + 32, A.acct, 16);
		fr[0] = HR_LINK;
		hkRandomBytes(fr + 1, 24);
		crypto_aead_lock(fr + 41, fr + 25, lk, fr + 1, NULL, 0, pt, 48);
		uint8_t bad[sizeof fr];
		memcpy(bad, fr, sizeof fr); bad[50] ^= 1;
		char mid[33];
		hkRelayDeviceId(mid, hrm.s_pub);
		hkRelaySend(&A, mid, bad, sizeof bad);
		usleep(300000);
		ck(!hr_has_k, "desktop: a tampered link frame is ignored");
		hkRelaySend(&A, mid, fr, sizeof fr);
		for (int i = 0; i < 50 && !hr_has_k; i++) usleep(100000);
		for (int i = 0; i < 50 && !(hr.acct[0] && hr_cur == &hr); i++) usleep(100000);
		ck(hr.acct[0] && !strcmp(hr.acct, A.acct) && strcmp(hr.id, mid), "desktop: this folder gets its own key, bound by the computer's");
		usleep(300000);
		ck(hr_has_k && !memcmp(hr_k, K, 32) && !strcmp(hr_acct, A.acct), "desktop: linked, the account key arrives");
		{
			char rp[PATH_MAX];
			hrPath(rp, sizeof rp);
			struct stat st;
			ck(stat(rp, &st) == 0 && (st.st_mode & 077) == 0, "desktop: ~/.hako/remote is private");
		}

		/* the phone's session. hako answers from its own stream, "<id>/<tag>" */
		char hra[HR_ADDR];
		snprintf(hra, sizeof hra, "%s/%s", hr.id, hr.tag);
		ck(strlen(hr.tag) == 8, "desktop: this :remote on has a stream of its own");
		hkNoise I;
		memset(&I, 0, sizeof I);
		memcpy(I.s, A.s, 32); I.has_s = 1;
		hkSessionPsk(I.psk, K); I.has_psk = 1;
		hkNoiseInit(&I, "XXpsk3", 1, (const uint8_t *)"hako session", 12);
		m[0] = HR_HS;
		n = hkNoiseWrite(&I, NULL, 0, m + 1, sizeof m - 1);
		hkRelaySend(&A, hr.id, m, (size_t)n + 1);
		n = relay_recv_from(&A, hra, m, sizeof m);
		ck(n > 1 && m[0] == HR_HS && hkNoiseRead(&I, m + 1, (size_t)n - 1, pl, sizeof pl) >= 0, "desktop: answers the session");
		n = hkNoiseWrite(&I, NULL, 0, m + 1, sizeof m - 1);
		hkRelaySend(&A, hr.id, m, (size_t)n + 1);
		hkNoiseCipher ptx, prx;
		hkNoiseSplit(&I, &ptx, &prx);
		static const char rq[] = "GET /api/state HTTP/1.1\r\nHost: relay\r\n\r\n";
		uint8_t plain[128];
		plain[0] = plain[1] = plain[2] = 0; plain[3] = 7; plain[4] = HR_DATA;
		memcpy(plain + 5, rq, sizeof rq - 1);
		m[0] = HR_TP;
		hkNoiseSeal(&ptx, NULL, 0, plain, 5 + sizeof rq - 1, m + 1);
		hkRelaySend(&A, hr.id, m, 1 + 5 + sizeof rq - 1 + 16);
		static char resp[65536];
		size_t rl = 0;
		int eof = 0;
		while (!eof && (n = relay_recv_from(&A, hra, m, sizeof m)) > 1) {
			long l = m[0] == HR_TP ? hkNoiseOpen(&prx, NULL, 0, m + 1, (size_t)n - 1, pl) : -1;
			if (l < 5 || pl[3] != 7) break;
			if (pl[4] == HR_EOF) eof = 1;
			else if (rl + (size_t)l - 5 < sizeof resp) { memcpy(resp + rl, pl + 5, (size_t)l - 5); rl += (size_t)l - 5; }
		}
		resp[rl] = '\0';
		ck(eof && !strncmp(resp, "HTTP/1.1 200", 12) && strstr(resp, "\"version\""),
		   "desktop: /api/state answers through the encrypted stream, no token needed");

		/* two windows of one browser, one device key, each its own stream: both
		   sessions stay up, neither takes the other's place */
		{
			hkRelay W[2];
			hkNoiseCipher wtx[2], wrx[2];
			int up = 1;
			for (int w = 0; w < 2; w++) {
				memset(&W[w], 0, sizeof W[w]);
				snprintf(W[w].url, sizeof W[w].url, "%s", url);
				memcpy(W[w].s, A.s, 32);
				memcpy(W[w].s_pub, A.s_pub, 32);
				snprintf(W[w].tag, sizeof W[w].tag, "w%d", w + 1);
				up = up && hkRelaySignIn(&W[w]) == 0 && hkRelayOpen(&W[w]) == 0;
			}
			usleep(400000);
			ck(up && !strcmp(W[0].id, A.id), "desktop: two windows of one browser sign in, same device");
			/* both handshakes at once, interleaved: the second must not reset the first */
			hkNoise H[2];
			for (int w = 0; w < 2; w++) {
				memset(&H[w], 0, sizeof H[w]);
				memcpy(H[w].s, A.s, 32); H[w].has_s = 1;
				hkSessionPsk(H[w].psk, K); H[w].has_psk = 1;
				hkNoiseInit(&H[w], "XXpsk3", 1, (const uint8_t *)"hako session", 12);
				m[0] = HR_HS;
				n = hkNoiseWrite(&H[w], NULL, 0, m + 1, sizeof m - 1);
				hkRelaySend(&W[w], hra, m, (size_t)n + 1);
			}
			int hs = 1;
			for (int w = 0; w < 2; w++) {
				n = relay_recv_from(&W[w], hra, m, sizeof m);
				hs = hs && n > 1 && m[0] == HR_HS && hkNoiseRead(&H[w], m + 1, (size_t)n - 1, pl, sizeof pl) >= 0;
			}
			for (int w = 0; w < 2; w++) {
				m[0] = HR_HS;
				n = hkNoiseWrite(&H[w], NULL, 0, m + 1, sizeof m - 1);
				hkRelaySend(&W[w], hra, m, (size_t)n + 1);
				hkNoiseSplit(&H[w], &wtx[w], &wrx[w]);
			}
			ck(hs, "desktop: two windows open sessions at the same time");
			usleep(200000);
			int both = 1;
			for (int round = 0; round < 2; round++)
				for (int w = 0; w < 2; w++) {
					uint8_t pt[128];
					int sid = 20 + round * 2 + w;
					pt[0] = pt[1] = pt[2] = 0; pt[3] = (uint8_t)sid; pt[4] = HR_DATA;
					memcpy(pt + 5, rq, sizeof rq - 1);
					m[0] = HR_TP;
					hkNoiseSeal(&wtx[w], NULL, 0, pt, 5 + sizeof rq - 1, m + 1);
					hkRelaySend(&W[w], hra, m, 1 + 5 + sizeof rq - 1 + 16);
					rl = 0; eof = 0;
					while (!eof && (n = relay_recv_from(&W[w], hra, m, sizeof m)) > 1) {
						long l = m[0] == HR_TP ? hkNoiseOpen(&wrx[w], NULL, 0, m + 1, (size_t)n - 1, pl) : -1;
						if (l < 5 || pl[3] != (uint8_t)sid) break;
						if (pl[4] == HR_EOF) eof = 1;
						else if (rl + (size_t)l - 5 < sizeof resp) { memcpy(resp + rl, pl + 5, (size_t)l - 5); rl += (size_t)l - 5; }
					}
					resp[rl] = '\0';
					both = both && eof && !strncmp(resp, "HTTP/1.1 200", 12);
				}
			ck(both, "desktop: each window gets its own answers, turn about, twice");
			for (int w = 0; w < 2; w++) hkRelayClose(&W[w]);
		}
		hsAttachOff();
		ck(!hr_on, "desktop: remote off ends the link");
	}
	hkRelayClose(&A);
	alarm(0);
}

/* --- ~/.hako/credentials is shared by every running hako: a save, a provider swap or
   a refresh in one must never log another out, for any provider. */
static void creds_wipe(void) {
	for (int i = 0; i < cl_creds_n; i++) {
		clCredClear(&cl_creds[i]);
		free(cl_creds[i].run_key);
	}
	memset(cl_creds, 0, sizeof cl_creds);
	cl_creds_n = 0; cl_creds_loaded = 0; cl_creds_unreadable = 0; cl_creds_old_format = 0;
	cl_creds_locked = 0; cl_creds_store = 0; cl_creds_keep_merged = 0;
	free(E.ai_api_key); E.ai_api_key = NULL;
	free(E.ai_oauth_refresh); E.ai_oauth_refresh = NULL;
	free(E.ai_oauth_provider); E.ai_oauth_provider = NULL;
	E.ai_oauth_expires_at = 0;
}

static void creds_row(const char *name, const char *key, const char *refresh, long exp) {
	clCred *c = clCredsUpsert(name);
	clCredClear(c);
	c->api_key = key ? strdup(key) : NULL;
	c->oauth_refresh = refresh ? strdup(refresh) : NULL;
	c->oauth_expires_at = exp;
	c->dirty = 1;
}

/* another hako, a whole process with its own table, saves one row */
static void creds_other(const char *name, const char *key, const char *refresh, long exp) {
	pid_t k = fork();
	if (k == 0) {
		creds_wipe();
		clCredsLoad();
		creds_row(name, key, refresh, exp);
		clCredsSave();
		_exit(0);
	}
	waitpid(k, NULL, 0);
}

/* what a hako starting now would read */
static int creds_disk_is(const char *name, const char *key, const char *refresh) {
	pid_t k = fork();
	if (k == 0) {
		creds_wipe();
		clCredsLoad();
		clCred *c = clCredsFind(name);
		_exit(c && clSameStr(c->api_key, key) && clSameStr(c->oauth_refresh, refresh) ? 0 : 1);
	}
	int st = 1;
	waitpid(k, &st, 0);
	return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

static void creds_write_v2(const char *path, const char *plain) {
	size_t n = strlen(plain);
	unsigned char *b = (unsigned char *)strdup(plain), key[32];
	clCredsKeyFor(NULL, key);
	clXorBuf(b, n, key);
	char *e = clB64Encode(b, n);
	FILE *f = fopen(path, "w");
	if (f) { fprintf(f, "%s\n%s\n", CL_CREDS_MAGIC_V2, e); fclose(f); }
	free(e); free(b);
}

static void creds_write_v1(const char *path, const char *host, const char *plain) {
	size_t n = strlen(plain);
	unsigned char *b = (unsigned char *)strdup(plain), key[32];
	clCredsKeyFor(host, key);
	clXorBuf(b, n, key);
	char *e = clB64Encode(b, n);
	FILE *f = fopen(path, "w");
	if (f) { fprintf(f, "%s\n%s\n", CL_CREDS_MAGIC_V1, e); fclose(f); }
	free(e); free(b);
}

/* What hako keeps under ~/.hako is this user's alone: the folder was 0755, so chats
   (0644) and typed history were readable by anyone on the machine. A sign-in's PKCE
   verifier left from an abandoned login is not used, and a key in a readable rc is said. */
static void secrets_at_rest_tests(void) {
	char tmpl[] = "/tmp/hakosecXXXXXX", *home = mkdtemp(tmpl), dir[600], was_home[PATH_MAX];
	ck(home != NULL, "secrets at rest: a scratch home");
	if (!home) return;
	snprintf(was_home, sizeof was_home, "%s", getenv("HOME") ? getenv("HOME") : "");
	setenv("HOME", home, 1);
	snprintf(dir, sizeof dir, "%s/.hako", home);
	mkdir(dir, 0755);
	char got[600];
	hkClawDirPath(got, sizeof got);
	struct stat st;
	ck(stat(dir, &st) == 0 && (st.st_mode & 0777) == 0700, "secrets at rest: ~/.hako is made 0700");

	hkOAuthPendingSave("fresh-verifier");
	char *v = hkOAuthPendingTake();
	ck(v && !strcmp(v, "fresh-verifier"), "secrets at rest: a sign-in in progress keeps its verifier");
	free(v);
	hkOAuthPendingSave("old-verifier");
	char pp[700];
	hkOAuthPendingPath(pp, sizeof pp);
	struct timeval old[2] = { { (long)hk_time_unix() - 3600, 0 }, { (long)hk_time_unix() - 3600, 0 } };
	utimes(pp, old);
	v = hkOAuthPendingTake();
	ck(!v && access(pp, F_OK) != 0, "secrets at rest: a verifier from an abandoned sign-in is dropped, not used");
	free(v);

	char rc[700];
	snprintf(rc, sizeof rc, "%s/.hakorc", home);
	FILE *f = fopen(rc, "w");
	if (f) { fputs("ai_api_key=sk-FAKE-EXAMPLE-0000\n", f); fclose(f); }
	chmod(rc, 0644);
	int fd[2];
	if (pipe(fd) == 0) {
		pid_t k = fork();
		if (k == 0) { dup2(fd[1], 2); close(fd[0]); hkRcParse(hk_rc_tabs[1], rc, 0); _exit(0); }
		close(fd[1]);
		char buf[512] = "";
		ssize_t n = read(fd[0], buf, sizeof buf - 1);
		if (n > 0) buf[n] = '\0';
		close(fd[0]);
		waitpid(k, NULL, 0);
		ck(strstr(buf, "other users can read it") && strstr(buf, "chmod 600") && !strstr(buf, "FAKE"),
		   "secrets at rest: a key in a readable rc is said, the key is not");
	}
	setenv("HOME", was_home, 1);
}

static void creds_tests(void) {
	char tmpl[] = "/tmp/hakocredsXXXXXX", path[PATH_MAX], keep_file[PATH_MAX], empty[PATH_MAX];
	char *dir = mkdtemp(tmpl);
	ck(dir != NULL, "creds: a scratch home");
	if (!dir) return;
	char *keep_home = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	char *keep_path = getenv("PATH") ? strdup(getenv("PATH")) : NULL;
	char *was_key = E.ai_api_key, *was_refresh = E.ai_oauth_refresh, *was_prov = E.ai_oauth_provider, *was_ep = E.ai_endpoint;
	long was_exp = E.ai_oauth_expires_at;
	enum aiProviderType was_type = E.ai_provider_type;
	E.ai_api_key = E.ai_oauth_refresh = E.ai_oauth_provider = NULL;
	E.ai_endpoint = NULL;
	E.ai_oauth_expires_at = 0;
	setenv("HOME", dir, 1);
	/* no curl to be found: a refresh that wrongly goes to the network just fails */
	snprintf(empty, sizeof empty, "%s/nothing", dir);
	mkdir(empty, 0700);
	setenv("PATH", empty, 1);
	clCredsPath(path, sizeof path);
	snprintf(keep_file, sizeof keep_file, "%s.unreadable", path);
	long later = hk_time_unix() + 3600;

	static const char *const every[] = { "anthropic", "chatgpt", "nous", "copilot", "github-models",
		"openrouter", "openai", "gemini", "deepseek", "groq", "custom" };
	size_t n_every = sizeof every / sizeof *every;

	/* a login made elsewhere survives a save here, for every provider */
	creds_wipe();
	clCredsLoad();
	creds_row("mine", "k0", NULL, 0);
	clCredsSave();
	for (size_t i = 0; i < n_every; i++) {
		char want[64];
		snprintf(want, sizeof want, "other-%s", every[i]);
		creds_other(every[i], want, "r", later);
		creds_row("mine", want, NULL, 0);	/* this hako, stale, changes its own row */
		clCredsSave();
		char label[128];
		snprintf(label, sizeof label, "creds: a save here keeps the %s login made elsewhere", every[i]);
		ck(creds_disk_is(every[i], want, "r"), label);
		ck(creds_disk_is("mine", want, NULL), "creds: and its own change");
	}

	/* a save with nothing changed never touches the file */
	long m0 = 0, m1 = 0;
	unlink(path);
	creds_wipe();
	clCredsSave();
	hk_fs_exists(path, NULL, &m0, NULL);
	ck(m0 == 0, "creds: nothing changed, nothing written");

	/* a swap away from a provider this hako holds nothing for */
	creds_wipe();
	clCredsLoad();
	hkApplyProviderAlias("deepseek");
	creds_other("deepseek", "dk", NULL, 0);
	clCredsSync();
	free(E.ai_api_key); E.ai_api_key = NULL;
	free(E.ai_oauth_refresh); E.ai_oauth_refresh = NULL;
	clCredsCaptureCurrent();
	clCredsSave();
	ck(creds_disk_is("deepseek", "dk", NULL), "creds: holding nothing is not a logout");

	/* logging out is still a logout, here and elsewhere */
	creds_wipe();
	clCredsLoad();
	creds_other("groq", "gk", NULL, 0);
	creds_row("mine", "k1", NULL, 0);
	clCredsSave();
	ck(creds_disk_is("groq", "gk", NULL), "creds: groq saved");
	pid_t lo = fork();
	if (lo == 0) {
		creds_wipe();
		clCredsLoad();
		creds_row("groq", NULL, NULL, 0);
		clCredsSave();
		_exit(0);
	}
	waitpid(lo, NULL, 0);
	creds_row("mine", "k2", NULL, 0);
	clCredsSave();
	ck(!creds_disk_is("groq", "gk", NULL), "creds: a logout elsewhere is not undone by a save here");

	/* 11-24: a sign-in to another account of the same provider showed the last one's usage until its first reply */
	{
		if (!G_AI.history) clInitAI(&G_AI);
		creds_wipe();
		hkApplyProviderAlias("anthropic");
		free(E.ai_oauth_provider); E.ai_oauth_provider = strdup("anthropic");
		free(E.ai_api_key); E.ai_api_key = strdup("FAKE-usage");
		hk_lim_who[0] = '\0';
		hkLimitsFromHeaders("anthropic-ratelimit-unified-5h-utilization: 0.4\r\n");
		int had = hk_lim_n;
		hkHandleSlash(&G_AI, ":login anthropic FAKE-code");   /* no curl on PATH here: it goes nowhere */
		char *j = NULL; size_t jl = 0, jc = 0;
		hkLimitsJson(&j, &jl, &jc);
		ck(had == 1 && j && strstr(j, "\"limits\":null"), "limits: signing in again shows no usage from the account before");
		free(j); j = NULL; jl = jc = 0;
		hkLimitsFromHeaders("anthropic-ratelimit-unified-5h-utilization: 0.4\r\n");
		hkHandleSlash(&G_AI, ":logout");
		hkLimitsJson(&j, &jl, &jc);
		ck(j && strstr(j, "\"limits\":null"), "limits: nor does a logout");
		free(j);
		hk_lim_who[0] = '\0'; hk_lim_n = 0;
	}

	/* a new login reaches a hako already running, and only if it held the old one */
	creds_wipe();
	hkApplyProviderAlias("anthropic");
	creds_other("anthropic", "a1", "r1", later);
	clCredsRestoreFor("anthropic");
	ck(E.ai_api_key && !strcmp(E.ai_api_key, "a1"), "creds: login read");
	creds_other("anthropic", "a2", "r2", later);
	clCredsSync();
	ck(E.ai_api_key && !strcmp(E.ai_api_key, "a2") && E.ai_oauth_refresh && !strcmp(E.ai_oauth_refresh, "r2"),
		"creds: a login elsewhere reaches a running hako");

	/* a refresh token another hako rotated is taken, not spent, for each that rotates */
	static const char *const rotate[] = { "anthropic", "chatgpt", "nous" };
	for (size_t i = 0; i < sizeof rotate / sizeof *rotate; i++) {
		creds_wipe();
		hkApplyProviderAlias(rotate[i]);
		creds_other(rotate[i], "old", "r1", hk_time_unix() - 10);
		clCredsRestoreFor(rotate[i]);
		char *real_prov = E.ai_oauth_provider;
		ck(real_prov && !strcmp(real_prov, rotate[i]), "creds: signed in to the rotating provider");
		creds_other(rotate[i], "new", "r2", later);
		/* this hako has the old one still: as if its turn began just before the rotation */
		int rc = clOAuthRefresh(NULL);
		char label[128];
		snprintf(label, sizeof label, "creds: %s refresh takes the token another hako rotated", rotate[i]);
		ck(rc == 0 && E.ai_api_key && !strcmp(E.ai_api_key, "new")
			&& E.ai_oauth_refresh && !strcmp(E.ai_oauth_refresh, "r2"), label);
	}

	/* a failed refresh logs nobody out: no network here, so this one fails */
	creds_wipe();
	hkApplyProviderAlias("chatgpt");
	creds_other("chatgpt", "ck", "cr", hk_time_unix() - 10);
	clCredsRestoreFor("chatgpt");
	ck(clOAuthRefresh(NULL) != 0, "creds: refresh fails with no network");
	ck(E.ai_oauth_refresh && !strcmp(E.ai_oauth_refresh, "cr") && creds_disk_is("chatgpt", "ck", "cr"),
		"creds: a failed refresh keeps the login");

	/* a key from the environment is for this run: the saved sign-in stays */
	creds_wipe();
	hkApplyProviderAlias("anthropic");
	creds_other("anthropic", "oa", "or", later);
	E.ai_api_key = strdup("envkey");
	clCredsAtStart(NULL);
	ck(E.ai_api_key && !strcmp(E.ai_api_key, "envkey") && !E.ai_oauth_refresh, "creds: the environment's key is used");
	ck(creds_disk_is("anthropic", "oa", "or"), "creds: and the saved sign-in is untouched");
	clCredsCaptureCurrent();
	clCredsSave();
	ck(creds_disk_is("anthropic", "oa", "or"), "creds: a swap away does not save the environment's key");
	hkApplyProviderAlias("deepseek");
	clCredsRestoreFor(hkProviderLabel());
	hkApplyProviderAlias("anthropic");
	clCredsRestoreFor(hkProviderLabel());
	ck(E.ai_api_key && !strcmp(E.ai_api_key, "envkey"), "creds: and a swap back still has it");

	/* each exported key goes to its own provider: the last in a list went to any address (12-28) */
	{
		static const char *const VAR[] = { "ANTHROPIC_API_KEY", "OPENAI_API_KEY", "GEMINI_API_KEY", "GOOGLE_API_KEY", "GROQ_API_KEY",
			"CEREBRAS_API_KEY", "DEEPSEEK_API_KEY", "MISTRAL_API_KEY", "TOGETHER_API_KEY", "FIREWORKS_API_KEY", "OPENROUTER_API_KEY",
			"XAI_API_KEY", "NOUS_API_KEY", "OLLAMA_API_KEY", "HAKO_API_KEY", "CLAW_API_KEY", "HAKO_PROVIDER", "HAKO_ENDPOINT", "HAKO_MODEL" };
		enum { VARS = sizeof VAR / sizeof *VAR };
		static const struct { const char *prov, *ep, *set, *key, *label; } T[] = {
			{ "openai",  NULL,                         "OPENAI GROQ XAI",       "OPENAI",    "openai" },
			{ "groq",    NULL,                         "OPENAI GROQ MISTRAL",   "GROQ",      "groq" },
			{ "groq",    NULL,                         "OPENAI",                NULL,        "groq" },
			{ "nous",    NULL,                         "OPENAI",                NULL,        "nous" },
			{ "openai",  "https://mine.example",       "OPENAI GROQ",           "OPENAI",    "openai" },
			{ "anthropic", NULL,                       "ANTHROPIC OPENAI GROQ", "ANTHROPIC", "anthropic" },
			{ NULL,      NULL,                         "GROQ",                  "GROQ",      "groq" },
			{ NULL,      NULL,                         "MISTRAL ANTHROPIC",     "ANTHROPIC", "anthropic" },
			{ NULL,      "https://api.groq.com/openai", "ANTHROPIC GROQ",       "GROQ",      "groq" },
			{ NULL,      NULL,                         "OLLAMA",                NULL,        "none" },
		};
		char *was[VARS], *pe = E.ai_endpoint;
		enum aiProviderType pt = E.ai_provider_type;
		for (int i = 0; i < VARS; i++) { const char *v = getenv(VAR[i]); was[i] = v ? strdup(v) : NULL; unsetenv(VAR[i]); }
		E.ai_endpoint = NULL;
		for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
			creds_wipe();
			E.ai_provider_type = AI_PROVIDER_NONE; free(E.ai_endpoint); E.ai_endpoint = NULL;
			if (T[i].prov) hkApplyProviderAlias(T[i].prov);
			if (T[i].ep) { free(E.ai_endpoint); E.ai_endpoint = strdup(T[i].ep); }
			char names[64], *sp = NULL, what[160];
			snprintf(names, sizeof names, "%s", T[i].set);
			for (char *w = strtok_r(names, " ", &sp); w; w = strtok_r(NULL, " ", &sp)) {
				char var[40]; snprintf(var, sizeof var, "%s_API_KEY", w); setenv(var, w, 1);
			}
			clApplyEnv();
			snprintf(what, sizeof what, "env keys: %s, with %s exported", T[i].prov ? T[i].prov : T[i].ep ? T[i].ep : "a first start", T[i].set);
			ck(!strcmp(hkProviderLabel(), T[i].label) && (T[i].key ? E.ai_api_key && !strcmp(E.ai_api_key, T[i].key) : !E.ai_api_key), what);
			for (int k = 0; k < VARS; k++) unsetenv(VAR[k]);
		}
		/* a sign-in is not put aside by another provider's key */
		creds_wipe();
		hkApplyProviderAlias("chatgpt");
		creds_other("chatgpt", "ck", "cr", later);
		setenv("OPENAI_API_KEY", "OPENAI", 1);
		clApplyEnv();
		clCredsAtStart(NULL);
		ck(E.ai_oauth_refresh && !strcmp(E.ai_oauth_refresh, "cr") && E.ai_api_key && !strcmp(E.ai_api_key, "ck"),
			"env keys: a ChatGPT sign-in is used with OPENAI_API_KEY exported");
		for (int i = 0; i < VARS; i++) { if (was[i]) setenv(VAR[i], was[i], 1); else unsetenv(VAR[i]); free(was[i]); }
		free(E.ai_endpoint); E.ai_endpoint = pe; E.ai_provider_type = pt;
	}

	/* a key in an old session file is the only copy: it still moves */
	creds_wipe();
	hkApplyProviderAlias("openai");
	E.ai_api_key = strdup("legacy");
	clCredsAtStart("legacy");
	ck(creds_disk_is("openai", "legacy", NULL), "creds: an old session file's key moves to the file");

	/* v1: read, moved to v2, and from then on no host name in it */
	char host[256] = "host";
	gethostname(host, sizeof host - 1);
	unlink(path);
	creds_write_v1(path, host, "[nous]\noauth_refresh=nr\noauth_expires_at=99\n\n");
	creds_wipe();
	hkApplyProviderAlias("openai");
	clCredsAtStart(NULL);
	char *body = hk_fs_read(path, 65536, NULL);
	ck(body && !strncmp(body, "HAKOCREDv3 file\n", 16), "creds: a v1 file moves to v3 at startup");
	free(body);
	ck(creds_disk_is("nous", NULL, "nr"), "creds: with its logins");

	/* a v1 file from another host name reads as noise: kept, and not taken for empty */
	unlink(path);
	creds_write_v1(path, "a-hostname-from-another-network", "[nous]\noauth_refresh=nr\n\n");
	char *noise = hk_fs_read(path, 65536, NULL);
	creds_wipe();
	clCredsLoad();
	ck(cl_creds_unreadable, "creds: another host's file is unreadable");
	hkApplyProviderAlias("deepseek");
	clCredsCaptureCurrent();
	clCredsSave();
	char *still = hk_fs_read(path, 65536, NULL);
	ck(still && noise && !strcmp(still, noise), "creds: a save with nothing to add leaves it alone");
	free(still);
	creds_row("mine", "k", NULL, 0);
	clCredsSave();
	char *kept = hk_fs_read(keep_file, 65536, NULL);
	ck(kept && noise && !strcmp(kept, noise), "creds: a real save keeps it beside the new file");
	free(kept); free(noise);
	ck(creds_disk_is("mine", "k", NULL), "creds: and writes the new one");

	/* v3: sealed with a key kept apart, which a test's home never takes from the keychain */
	ck(clKeyStoreHere() == CL_KEY_FILE, "creds v3: a HOME that is not the account's own never reaches the keychain");
	char keyf[PATH_MAX + 8];
	snprintf(keyf, sizeof keyf, "%s.key", path);
	unlink(path); unlink(keyf); unlink(keep_file);
	creds_wipe();
	creds_row("openai", "sk-FAKE-sealed-123", NULL, 0);
	clCredsSave();
	body = hk_fs_read(path, 65536, NULL);
	struct stat kst;
	ck(body && !strncmp(body, "HAKOCREDv3 file\n", 16) && !strstr(body, "sk-FAKE"), "creds v3: a save seals the file");
	ck(stat(keyf, &kst) == 0 && (kst.st_mode & 0777) == 0600, "creds v3: its key is beside it, this user's alone");
	{                                              /* what v2 could undo, v3 does not give up */
		size_t n = 0;
		char *nl = body ? strchr(body, '\n') : NULL, b64[4096] = "";
		for (const char *q = nl ? nl + 1 : ""; *q && strlen(b64) < sizeof b64 - 1; q++) if (*q != '\n') strncat(b64, q, 1);
		unsigned char *raw = clB64Decode(b64, &n), k2[32];
		clCredsKeyFor(NULL, k2);
		if (raw) clXorBuf(raw, n, k2);
		ck(raw && !memmem(raw, n, "sk-FAKE", 7), "creds v3: the old obfuscation key does not open it");
		free(raw);
	}
	ck(creds_disk_is("openai", "sk-FAKE-sealed-123", NULL), "creds v3: and a hako starting now reads it");
	free(body);

	/* v2 moves to v3 at start, with its logins */
	unlink(path);
	creds_write_v2(path, "[deepseek]\napi_key=dk-FAKE\n\n");
	creds_wipe();
	hkApplyProviderAlias("openai");
	clCredsAtStart(NULL);
	body = hk_fs_read(path, 65536, NULL);
	ck(body && !strncmp(body, "HAKOCREDv3 file\n", 16) && creds_disk_is("deepseek", "dk-FAKE", NULL), "creds v3: a v2 file moves to v3 at startup, logins and all");
	free(body);

	/* a changed file opens as nothing: kept aside, never read as empty */
	body = hk_fs_read(path, 65536, NULL);
	if (body) { char *nl = strchr(body, '\n'); if (nl && nl[5]) nl[5] = nl[5] == 'A' ? 'B' : 'A'; FILE *f = fopen(path, "w"); if (f) { fputs(body, f); fclose(f); } }
	creds_wipe();
	clCredsLoad();
	ck(cl_creds_unreadable && !clCredsFind("deepseek"), "creds v3: a file changed under its seal does not open");
	creds_row("mine", "k", NULL, 0);
	clCredsSave();
	char *aside = hk_fs_read(keep_file, 65536, NULL);
	ck(aside && body && !strcmp(aside, body) && creds_disk_is("mine", "k", NULL), "creds v3: a save keeps it aside and writes a new one");
	free(aside); free(body);
	unlink(keep_file);

	/* its key out of reach (a locked keychain): read as nothing, and never written over.
	   root reads a 0000 file anyway (the FreeBSD release VM builds as root), so there
	   the key cannot be put out of reach this way; every non-root run checks it */
	if (geteuid() == 0) printf("  skip creds v3 locked key: running as root\n");
	else {
		chmod(keyf, 0000);
		body = hk_fs_read(path, 65536, NULL);
		creds_wipe();
		clCredsLoad();
		ck(cl_creds_locked && !cl_creds_unreadable, "creds v3: a key that cannot be read now locks the file");
		creds_row("newer", "n", NULL, 0);
		clCredsSave();
		char *same = hk_fs_read(path, 65536, NULL);
		ck(same && body && !strcmp(same, body) && access(keep_file, F_OK) != 0, "creds v3: a locked file is not saved over, or moved");
		free(same); free(body);
		chmod(keyf, 0600);
		ck(creds_disk_is("mine", "k", NULL), "creds v3: and opens again once its key does");
	}

	/* its key gone: the file cannot open again, so it goes aside and logins can be made anew */
	unlink(keyf);
	creds_wipe();
	clCredsLoad();
	ck(cl_creds_unreadable && !cl_creds_locked, "creds v3: a file whose key is gone reads as unreadable, not locked");
	creds_row("again", "a", NULL, 0);
	clCredsSave();
	ck(creds_disk_is("again", "a", NULL) && access(keep_file, F_OK) == 0, "creds v3: a new key, a new file, the old one kept aside");
	unlink(keep_file);

	/* every sign-in is itself again at the next start. Copilot's was not: it calls itself
	   github-copilot, its row is copilot, so it was never kept, and the next start (in the
	   app and on a phone's browser the next line) asked for a key (12-26) */
	static const char *const sign_ins[][2] = { { "anthropic", "anthropic" }, { "chatgpt", "chatgpt" }, { "nous", "nous" },
		{ "github-copilot", "copilot" }, { "github-models", "github-models" } };
	for (size_t i = 0; i < sizeof sign_ins / sizeof *sign_ins; i++) {
		creds_wipe();
		unlink(path);
		hkApplyProviderAlias(sign_ins[i][0]);
		E.ai_api_key = strdup("FAKE-pass"); E.ai_oauth_refresh = strdup("FAKE-again");
		E.ai_oauth_provider = strdup(sign_ins[i][0]); E.ai_oauth_expires_at = later;
		clCredsCaptureCurrent();
		clCredsSave();
		int kept_it = creds_disk_is(sign_ins[i][1], "FAKE-pass", "FAKE-again");
		creds_wipe();
		clCredsAtStart(NULL);
		char label[160];
		snprintf(label, sizeof label, "creds: a %s sign-in is there at the next start, and is still one", sign_ins[i][0]);
		ck(kept_it && hkOAuthIs(sign_ins[i][0]) && clSameStr(E.ai_api_key, "FAKE-pass") && clSameStr(E.ai_oauth_refresh, "FAKE-again")
		   && !strcmp(hkProviderLabel(), sign_ins[i][1]), label);
		/* made anew in another hako, it reaches this one, under its own name too */
		creds_other(sign_ins[i][1], "FAKE-pass-2", "FAKE-again-2", later);
		clCredsSync();
		snprintf(label, sizeof label, "creds: and a %s one made in another hako reaches this one", sign_ins[i][0]);
		ck(hkOAuthIs(sign_ins[i][0]) && clSameStr(E.ai_api_key, "FAKE-pass-2"), label);
	}
	/* and leaving one takes the other's pass along. The old sign-in named the provider, wherever
	   hako talked to by then, so GitHub's went on to the next one (12-26) */
	static const char *const leave[][2] = { { "copilot", "nous" }, { "github-models", "nous" }, { "nous", "copilot" }, { "chatgpt", "github-models" } };
	for (size_t i = 0; i < sizeof leave / sizeof *leave; i++) {
		creds_wipe();
		unlink(path);
		for (size_t k = 0; k < sizeof sign_ins / sizeof *sign_ins; k++) {
			char pass[64];
			snprintf(pass, sizeof pass, "FAKE-pass-%s", sign_ins[k][1]);
			creds_row(sign_ins[k][1], pass, "FAKE-again", later);
		}
		clCredsSave();
		hkApplyProviderAlias(leave[i][0]);
		clCredsRestoreFor(leave[i][0]);
		char line[64], want[64], label[160];
		snprintf(line, sizeof line, ":provider %s", leave[i][1]);
		hkHandleSlash(&G_AI, line);
		snprintf(want, sizeof want, "FAKE-pass-%s", leave[i][1]);
		snprintf(label, sizeof label, "creds: from %s to %s, its own pass goes there", leave[i][0], leave[i][1]);
		ck(!strcmp(hkProviderLabel(), leave[i][1]) && clSameStr(E.ai_api_key, want), label);
	}
	unlink(path);

	/* an older hako (v2 only) moved our v3 file aside and wrote its own: both come back */
	creds_wipe();
	creds_row("anthropic", "ak-FAKE", NULL, 0);
	clCredsSave();
	rename(path, keep_file);
	creds_write_v2(path, "[openai]\napi_key=ok-FAKE\n\n");
	creds_wipe();
	hkApplyProviderAlias("openai");
	clCredsAtStart(NULL);
	body = hk_fs_read(path, 65536, NULL);
	ck(body && !strncmp(body, "HAKOCREDv3 file\n", 16) && creds_disk_is("anthropic", "ak-FAKE", NULL) && creds_disk_is("openai", "ok-FAKE", NULL)
	   && access(keep_file, F_OK) != 0, "creds v3: logins an older hako moved aside come back, and the file it moved goes");
	free(body);
#ifdef __APPLE__
	/* the real keychain, by hand only (HAKO_TEST_KEYCHAIN=1): an item named for this
	   scratch home, removed after, so the person's own sign-ins are never touched */
	if (getenv("HAKO_TEST_KEYCHAIN")) {
		setenv("HAKO_KEYSTORE", "keychain", 1);
		unlink(path); unlink(keyf);
		creds_wipe();
		creds_row("gemini", "gk-FAKE-chain", NULL, 0);
		clCredsSave();
		body = hk_fs_read(path, 65536, NULL);
		ck(body && !strncmp(body, "HAKOCREDv3 keychain\n", 20) && access(keyf, F_OK) != 0, "creds keychain: sealed, its key in the keychain, no key file");
		ck(creds_disk_is("gemini", "gk-FAKE-chain", NULL), "creds keychain: and read back through it");
		free(body);
		char acct[24], cmd[PATH_MAX + 200];
		clKeyAccount(acct);
		snprintf(cmd, sizeof cmd, "HOME='%s' /usr/bin/security delete-generic-password -a %s -s " CL_KEY_SERVICE " >/dev/null 2>&1", clChainHome(), acct);
		ck(system(cmd) == 0, "creds keychain: the test's item is removed");
		creds_wipe();
		cl_key_cache_for[0] = '\0';                   /* a hako starting now */
		clCredsLoad();
		ck(cl_creds_unreadable && !cl_creds_locked, "creds keychain: a missing item is no key, not a locked keychain");
		unsetenv("HAKO_KEYSTORE");
	}
#endif

	/* many at once: every row lands, and the file is never half written */
	creds_wipe();
	creds_row("seed", "s", NULL, 0);
	clCredsSave();
	pid_t reader = fork();
	if (reader == 0) {
		for (;;) {
			char *r = hk_fs_read(path, 65536, NULL);
			if (!r || strncmp(r, CL_CREDS_MAGIC, strlen(CL_CREDS_MAGIC))) _exit(3);
			free(r);
		}
	}
	pid_t kids[8];
	for (int k = 0; k < 8; k++) {
		kids[k] = fork();
		if (kids[k] == 0) {
			char name[16], key[16];
			snprintf(name, sizeof name, "p%d", k);
			snprintf(key, sizeof key, "k%d", k);
			for (int i = 0; i < 40; i++) {
				creds_wipe();
				clCredsLoad();
				if (cl_creds_unreadable) _exit(3);
				creds_row(name, key, NULL, 0);
				clCredsSave();
				snprintf(key, sizeof key, "k%d", k);
				creds_row(name, i & 1 ? key : "x", NULL, 0);
				clCredsSave();
			}
			_exit(0);
		}
	}
	int torn = 0;
	for (int k = 0; k < 8; k++) { int st = 0; waitpid(kids[k], &st, 0); if (!WIFEXITED(st) || WEXITSTATUS(st)) torn = 1; }
	int reader_st = 0;
	kill(reader, SIGKILL);
	waitpid(reader, &reader_st, 0);
	if (WIFEXITED(reader_st)) torn = 1;
	ck(!torn, "creds: no hako ever reads a half written file");
	int all = 1;
	for (int k = 0; k < 8; k++) {
		char name[16], key[16];
		snprintf(name, sizeof name, "p%d", k);
		snprintf(key, sizeof key, "k%d", k);
		if (!creds_disk_is(name, key, NULL)) all = 0;
	}
	ck(all, "creds: eight hakos saving at once lose no row");
	struct stat st;
	ck(stat(path, &st) == 0 && (st.st_mode & 0777) == 0600, "creds: the file stays 0600");
	char tmp_left[PATH_MAX + 8];
	snprintf(tmp_left, sizeof tmp_left, "%s.tmp", path);
	ck(!hk_fs_exists(tmp_left, NULL, &m1, NULL), "creds: no temp file left");

	/* a refresh is for a bad credential, not any error: each one spends a rotating token */
	ck(!hkAuthFailure("{\"error\":{\"type\":\"usage_limit_reached\",\"message\":\"The usage limit has been reached\"}}"),
		"creds: a usage limit spends no refresh");
	ck(!hkAuthFailure("{\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overloaded\"}}"), "creds: an outage spends no refresh");
	ck(!hkAuthFailure("{\"detail\":\"rate limit\"}"), "creds: a rate limit spends no refresh");
	ck(hkAuthFailure("{\"error\":{\"message\":\"Provided authentication token is expired. Please try signing in again.\"}}"),
		"creds: an expired token does");
	ck(hkAuthFailure("{\"error\":{\"type\":\"authentication_error\"}}"), "creds: a refused key does");
	ck(hkAuthFailure(""), "creds: no answer at all still tries");

	creds_wipe();
	if (keep_home) { setenv("HOME", keep_home, 1); free(keep_home); } else unsetenv("HOME");
	if (keep_path) { setenv("PATH", keep_path, 1); free(keep_path); }
	free(E.ai_endpoint);
	E.ai_api_key = was_key; E.ai_oauth_refresh = was_refresh; E.ai_oauth_provider = was_prov; E.ai_endpoint = was_ep;
	E.ai_oauth_expires_at = was_exp; E.ai_provider_type = was_type;
	char cmd[PATH_MAX + 16];
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
	if (system(cmd)) {}
}

/* This binary as a stand-in engine (hkHakmEnsure runs `<hakm> <weights> --serve --ctx N`):
   "ok" to every request, after a 24 KB line on stderr when the weights say "flood". */
static int fake_hakm(const char *mode) {
	char line[256];
	while (fgets(line, sizeof line, stdin)) {
		int n = atoi(line);
		for (int i = 0; i < n; i++) {
			char role[64], lenl[64];
			if (!fgets(role, sizeof role, stdin) || !fgets(lenl, sizeof lenl, stdin)) return 0;
			for (long k = atol(lenl); k > 0; k--) if (getchar() == EOF) return 0;
		}
		if (!strcmp(mode, "flood")) {
			static char junk[24 * 1024];
			memset(junk, 's', sizeof junk - 1);
			fwrite(junk, 1, sizeof junk - 1, stderr);         /* blocks once its pipe is full */
			fputc('\n', stderr);
			fflush(stderr);
		}
		printf("R2\nok");
		fflush(stdout);
	}
	return 0;
}

static const char *self_exe;
static void on_engine_hang(int sig) {
	(void)sig;
	static const char m[] = "FAIL engine: hako hung once the engine's stderr pipe was full\n";
	if (write(1, m, sizeof m - 1) < 0) {}
	_exit(1);
}

/* 12-05 (the engine chat): hako read the engine's stderr only in debug or after a
   failure, so its stats line a turn filled the pipe and both sides waited for good */
static void engine_pipe_tests(void) {
#ifndef _WIN32
	if (!self_exe) { ck(0, "engine: own path"); return; }
	const char *self = self_exe;
	signal(SIGALRM, on_engine_hang);
	alarm(30);
	int ok = hkHakmEnsure(self, "flood") == 0;
	for (int i = 0; ok && i < 5; i++) {
		static const char req[] = "1 8 0 0\nuser\n2\nhi";
		char *eng = NULL, *r = hkHakmRoundtrip(req, sizeof req - 1, &eng);
		ok = r && !strcmp(r, "ok");
		free(r);
		free(eng);
	}
	alarm(0);
	signal(SIGALRM, SIG_DFL);
	ck(ok, "engine: five turns with a 24 KB stderr line each");
	char said[256];
	ck(hkHakmErrText(said, sizeof said) && strlen(said) > 200 && strspn(said, "s") == strlen(said),
	   "engine: the last of what it said is kept for a failure");
	hkHakmKill();
#endif
}

/* A page connecting gets the past without the pieces its replies came in: only those of the
   one still being written, and the count it is told is the count it gets (12-22, a long chat
   opened on the phone). */
static int ring_sent(const char *last, char *word, size_t cap, char *all, size_t acap) {
	FILE *f = tmpfile();
	char req[160];
	snprintf(req, sizeof req, "GET /api/events HTTP/1.1\r\nHost: x%s%s\r\n\r\n", last ? "\r\nLast-Event-ID: " : "", last ? last : "");
	int stop = hs_listen_stop, n = 0;
	hs_listen_stop = 1;                                /* everything there is, then the stream ends */
	hsServeEvents(fileno(f), req);
	hs_listen_stop = stop;
	rewind(f);
	size_t got = fread(all, 1, acap - 1, f);
	all[got] = '\0';
	fclose(f);
	const char *d = strstr(all, "data: ");
	snprintf(word, cap, "%.*s", d ? (int)strcspn(d + 6, "\n") : 0, d ? d + 6 : "");
	for (const char *p = all; (p = strstr(p, "\nid: ")) != NULL; p++) n++;
	return n;
}
static void ring_pieces_tests(void) {
	static char all[65536];
	char word[96], want[96], id[48];
	hsRingReset();
	hkServePush("{\"type\":\"message\",\"role\":\"user\",\"text\":\"one\"}");
	hkServePush("{\"type\":\"usage\",\"text\":\"1 call\"}");
	hkServePush("{\"type\":\"delta\",\"text\":\"old \"}");
	long mid = HS.ring_next - 1;
	hkServePush("{\"type\":\"delta\",\"text\":\"piece\"}");
	hkServePush("{\"type\":\"message\",\"role\":\"ai\",\"text\":\"old piece\"}");
	hkServePush("{\"type\":\"done\",\"turn\":1}");
	hkServePush("{\"type\":\"message\",\"role\":\"user\",\"text\":\"two\"}");
	hkServePush("{\"type\":\"usage\",\"text\":\"2 calls\"}");
	hkServePush("{\"type\":\"delta\",\"text\":\"half a \"}");
	hkServePush("{\"type\":\"delta\",\"text\":\"reply\"}");
	int n = ring_sent(NULL, word, sizeof word, all, sizeof all);
	snprintf(want, sizeof want, "{\"type\":\"replay\",\"n\":%d}", n);
	ck(n == 7 && !strstr(all, "\"piece\"") && !strstr(all, "\"1 call\"") && strstr(all, "old piece"), "ring: a page connecting gets a finished reply whole, not the pieces it came in");
	ck(strstr(all, "\"2 calls\"") && strstr(all, "half a ") && strstr(all, "\"reply\""), "ring: and every piece of the one still being written");
	ck(!strcmp(word, want), "ring: the count it is told is the count it gets");
	snprintf(id, sizeof id, "%s-%ld", HS.ring_id, mid);
	n = ring_sent(id, word, sizeof word, all, sizeof all);
	snprintf(want, sizeof want, "{\"type\":\"resumed\",\"n\":%d}", n);
	ck(n == 6 && !strstr(all, "\"piece\"") && strstr(all, "old piece") && !strcmp(word, want), "ring: one that comes back mid-reply gets the reply, not the rest of its pieces");
	hsRingReset();
}

/* 12-30, a long session emptied a Nous and a ChatGPT plan: what is sent, what is read back, and what a fold leaves */
static void tokens_tests(void) {
	char *ep0 = E.ai_endpoint, *m0 = E.ai_model, *k0 = E.ai_api_key, *o0 = E.ai_oauth_provider;
	int p0 = E.ai_provider_type, t0 = E.ai_tools_enabled, c0 = E.ai_prompt_cache, s0 = E.ai_stream, w0 = E.ai_context_window, x0 = E.ai_max_tokens;
	E.ai_prompt_cache = 1; E.ai_stream = 1; E.ai_tools_enabled = 0; E.ai_oauth_provider = NULL; E.ai_context_window = 0;
	E.ai_provider_type = AI_PROVIDER_OPENAI;

	/* a streamed reply's cached tokens were dropped on the way to the count */
	hkSseAcc a; memset(&a, 0, sizeof a);
	free(hkSseFeed(&a, "data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"ok\"}}]}"));
	free(hkSseFeed(&a, "data: {\"choices\":[],\"usage\":{\"prompt_tokens\":1000,\"completion_tokens\":4,\"prompt_tokens_details\":{\"cached_tokens\":900,\"cache_write_tokens\":60}}}"));
	free(hkSseFeed(&a, "data: [DONE]"));
	char *body = hkSseFinish(&a);
	aiData u; clInitAI(&u);
	E.ai_model = "anthropic/claude-haiku-5.5";
	hkUpdateUsage(&u, body);
	ck(u.total_cache_read == 900 && u.total_cache_write == 60, "tokens: a streamed reply keeps what was read from the cache");
	ck(u.cache_live, "tokens: and the chat knows its provider keeps the prompt");
	free(body); hkSseFree(&a);

	/* ChatGPT's end of a reply holds an image tool's zeros before its own count */
	aiData g; clInitAI(&g);
	E.ai_model = "gpt-6-luna";
	hkUpdateUsage(&g, "data: {\"type\":\"response.completed\",\"response\":{\"tool_usage\":{\"image_gen\":{\"input_tokens\":0,\"input_tokens_details\":{\"cached_tokens\":0},\"output_tokens\":0}},"
	                  "\"usage\":{\"input_tokens\":2812,\"input_tokens_details\":{\"cached_tokens\":2688},\"output_tokens\":7}}}");
	ck(g.last_in_tokens == 2812 && g.total_out_tokens == 7 && g.total_cache_read == 2688, "tokens: ChatGPT's own count is read, not its image tool's zero");

	/* every provider is told which chat this is, and where to keep it */
	aiData d; memset(&d, 0, sizeof d); pthread_mutex_init(&d.lock, NULL);
	d.system_prompt = strdup("the rules");
	aiPushMessage(&d, "user", "look");
	aiPushMessageRaw(&d, "assistant", "\"content\":null,\"tool_calls\":[{\"id\":\"c1\",\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{}\"}}]", 2);
	aiPushMessageRaw(&d, "tool", "\"tool_call_id\":\"c1\",\"content\":\"line one\"", 2);
	hkReqParts rp;
	char *sid0 = E.session_id; E.session_id = "0123456789ab";
	E.ai_api_key = "sk-FAKE-test"; E.ai_model = "anthropic/claude-haiku-5.5"; E.ai_endpoint = "https://inference-api.nousresearch.com";
	ck(aiBuildRequest(&d, AI_PROVIDER_OPENAI, &rp) == 0, "tokens: a nous request builds");
	ckstr(rp.body, "\"session_id\":\"", "tokens: Nous keeps a chat on one machine by its session_id");
	ckstr(rp.body, "[{\"type\":\"text\",\"text\":\"line one\",\"cache_control\":{\"type\":\"ephemeral\"}}]", "tokens: a tool's result is marked too, or a long task is read anew at every call");
	ck(hkJsonSkip(rp.body, 0) && !*hkJsonSkip(rp.body, 0), "tokens: and the request stays valid JSON");
	free(rp.url); free(rp.headers); free(rp.body);
	E.ai_endpoint = "https://api.openai.com"; E.ai_model = "gpt-6.2-sol";
	ck(aiBuildRequest(&d, AI_PROVIDER_OPENAI, &rp) == 0, "tokens: an openai request builds");
	ckstr(rp.body, "\"prompt_cache_key\":\"", "tokens: OpenAI by its prompt_cache_key");
	cknot(rp.body, "session_id", "tokens: and no field it does not know");
	free(rp.url); free(rp.headers); free(rp.body);
	E.ai_endpoint = "https://chatgpt.com/backend-api/codex"; E.ai_oauth_provider = "chatgpt";
	ck(aiBuildRequest(&d, AI_PROVIDER_OPENAI, &rp) == 0, "tokens: a chatgpt request builds");
	ckstr(rp.body, "\"input\":[{\"role\":\"developer\",\"content\":\"the rules\"}", "tokens: the prompt opens ChatGPT's input, where it is kept");
	cknot(rp.body, "\"instructions\"", "tokens: and is not sent as instructions, which are read at full price each time");
	ckstr(rp.headers, "session-id: ", "tokens: with the chat's id beside it");
	free(rp.url); free(rp.headers); free(rp.body);
	E.ai_oauth_provider = NULL; E.session_id = sid0;

	/* a window of a million is not to be filled: every call pays for all of it */
	E.ai_provider_type = AI_PROVIDER_ANTHROPIC; E.ai_endpoint = NULL; E.ai_model = "claude-opus-5-6";
	ck(hkContextWindow() > HK_CTX_ROOM && hkContextRoom() == HK_CTX_ROOM, "tokens: a chat folds long before a big window is full");
	E.ai_context_window = 400000; ck(hkContextRoom() == 400000, "tokens: context_window= in the rc has the last word");
	E.ai_context_window = 0;

	/* the reply's room: 2048 by default had been lifted to 4096, whatever the model could do */
	E.ai_max_tokens = 0;
	E.ai_provider_type = AI_PROVIDER_OPENAI; E.ai_endpoint = "https://openrouter.ai/api/v1";
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "anthropic/claude-opus-5.6") == 16000 && hkOutputCap(AI_PROVIDER_OPENAI, "openai/gpt-6.2-sol") == 16000,
	   "tokens: a router holds the price of the whole reply, so it is asked for less");
	E.ai_endpoint = "https://api.groq.com/openai";
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "qwen/qwen3.8-27b") == 4096, "tokens: Groq counts it into the minute");
	E.ai_endpoint = NULL;
	ck(hkOutputCap(AI_PROVIDER_OPENAI, "gemini-helium") == 16000 && hkOutputCap(AI_PROVIDER_OPENAI, "deepseek-flash") == 16000, "tokens: a model that thinks gets room to answer as well");

	/* old outputs leave when the provider's copy has run out, not while it is good */
	E.ai_provider_type = AI_PROVIDER_ANTHROPIC; E.ai_model = "claude-opus-5-6";
	aiData o; clInitAI(&o);
	static char big[9000], msg[9400];
	memset(big, 'y', sizeof big - 1);
	aiPushMessage(&o, "user", "start");
	aiPushMessageRaw(&o, "assistant", "[{\"type\":\"tool_use\",\"id\":\"t1\",\"name\":\"shell\",\"input\":{\"command\":\"ls\"}}]", 1);
	snprintf(msg, sizeof msg, "[{\"type\":\"tool_result\",\"tool_use_id\":\"t1\",\"content\":\"%s\"}]", big);
	aiPushMessageRaw(&o, "user", msg, 1);
	for (int i = 0; i < 8; i++) aiPushMessage(&o, i % 2 ? "user" : "assistant", "and on");
	o.cache_live = 1; o.call_at = hk_time_unix() - 60;
	hkSlimWhenCold(&o);
	ck(strlen(o.messages[2].content) > 9000 && !o.cache_slow, "tokens: a minute later nothing is trimmed, the provider still has it");
	o.call_at = hk_time_unix() - 400;
	hkSlimWhenCold(&o);
	ck(strlen(o.messages[2].content) < 2000 && strstr(o.messages[2].content, "of this old output taken out"), "tokens: after six minutes the old output goes");
	ck(hkJsonSkip(o.messages[2].content, 0) && !*hkJsonSkip(o.messages[2].content, 0), "tokens: and what stays is valid JSON");
	ck(o.cache_slow, "tokens: a person that slow gets Claude's hour");
	G_AI.cache_slow = 1; ckstr(hkCacheMark(), "\"ttl\":\"1h\"", "tokens: which the marks ask for"); G_AI.cache_slow = 0;

	/* a fold with a summary, in the middle of a task */
	aiData f; clInitAI(&f);
	aiPushMessage(&f, "user", "build the parser");
	for (int i = 0; i < 6; i++) {
		aiPushMessage(&f, "user", i ? "go on with the next part of it" : "never touch main.c");
		snprintf(msg, sizeof msg, "a long answer %d %.900s", i, big);
		aiPushMessage(&f, "assistant", msg);
	}
	snprintf(msg, sizeof msg, "now fix the leak, THE WHOLE REQUEST %.600s ENDS HERE", big);
	aiPushMessage(&f, "user", msg);
	for (int i = 0; i < 8; i++) {
		aiPushMessageRaw(&f, "assistant", "[{\"type\":\"tool_use\",\"id\":\"t1\",\"name\":\"shell\",\"input\":{\"command\":\"make\"}}]", 1);
		aiPushMessageRaw(&f, "user", "[{\"type\":\"tool_result\",\"tool_use_id\":\"t1\",\"content\":\"fine\"}]", 1);
	}
	ck(hkCompactHistory(&f, "GOAL: a parser. RULES: main.c stays.") > 0, "tokens: a chat folds with a summary");
	ckstr(f.messages[1].content, "GOAL: a parser. RULES: main.c stays.", "tokens: the summary stands in the digest");
	ckstr(f.messages[1].content, "you: never touch main.c", "tokens: beside it the user's own lines, word for word");
	cknot(f.messages[1].content, "a long answer", "tokens: and not the replies it sums up");
	ck(!f.messages[2].raw && strstr(f.messages[2].content, "THE WHOLE REQUEST") && strstr(f.messages[2].content, "ENDS HERE"), "tokens: the request being worked on stays whole");
	ck(f.messages[3].raw && !strcmp(f.messages[3].role, "assistant"), "tokens: with the work on it right after");
	aiData q; clInitAI(&q);
	aiPushMessage(&q, "user", "build the parser");
	for (int i = 0; i < 9; i++) { snprintf(msg, sizeof msg, "%.900s", big); aiPushMessage(&q, "assistant", msg); }
	aiPushMessage(&q, "user", "next"); aiPushMessage(&q, "assistant", "ok");
	ck(hkCompactHistory(&q, "GOAL: a parser.") > 0, "tokens: a chat with none of the user's lines in the middle folds");
	cknot(q.messages[1].content, "own lines", "tokens: and says nothing of lines there are none of");

	/* a new chat had the old one's task list in its prompt */
	free(hk_todo); hk_todo = strdup("[ ] an old chat's task\n");
	aiData n; clInitAI(&n);
	hkSessionFresh(&n);
	ck(!hk_todo, "tokens: a new chat starts without the last one's task list");
	hkSet(&E.session_id, strdup("feedfacefeed"));
	aiPushMessage(&n, "user", "an old line");
	hkHandleSlash(&n, ":clear");
	ck(n.message_count == 0 && E.session_id && strcmp(E.session_id, "feedfacefeed"), "tokens: :clear begins a new chat, or the old one was back at the next start");

	/* ChatGPT's plan is said as what is left of it */
	int was_n = hk_lim_n; hkLim was_l = hk_lim[0];
	hk_lim_n = 1; memset(&hk_lim[0], 0, sizeof hk_lim[0]);
	E.ai_oauth_provider = "chatgpt"; hkLimWho(); hk_lim_n = 1;       /* asked first who is signed in, or the numbers go with the last one */
	snprintf(hk_lim[0].name, sizeof hk_lim[0].name, "5h"); hk_lim[0].pct = 94; hk_lim[0].reset = hk_time_unix() + 7230;
	hk_lim_warned_reset = -1; hk_lim_warned_at = 0;
	char *j = NULL; size_t jl = 0, jc = 0;
	n.history_count = 0; hkLimitsWarn(&n);
	ck(n.history_count == 1 && strstr(n.history[0], "5h 6% left, resets in"), "tokens: ChatGPT's window is said as what is left");
	hkLimitsJson(&j, &jl, &jc);
	ck(j && strstr(j, "\"pct\":94") && strstr(j, "\"left\":1"), "tokens: the wire keeps what is used and says which way to show it");
	free(j); j = NULL; jl = jc = 0;
	E.ai_oauth_provider = "anthropic"; hkLimWho(); hk_lim_n = 1;
	snprintf(hk_lim[0].name, sizeof hk_lim[0].name, "5h"); hk_lim[0].pct = 94;
	hkLimitsJson(&j, &jl, &jc);
	ck(j && strstr(j, "\"pct\":94") && !strstr(j, "\"left\""), "tokens: Claude's still counts up");
	free(j);
	hk_lim_n = was_n; hk_lim[0] = was_l;

	E.ai_endpoint = ep0; E.ai_model = m0; E.ai_api_key = k0; E.ai_oauth_provider = o0; E.ai_provider_type = p0; E.ai_tools_enabled = t0;
	E.ai_prompt_cache = c0; E.ai_stream = s0; E.ai_context_window = w0; E.ai_max_tokens = x0;
}

/* 12-30: "one as chatgpt and one as openai is too confusing". A name is a sign-in, with -api it is a key, and both can be saved */
static void names_tests(void) {
	char tmpl[] = "/tmp/hakonamesXXXXXX", *dir = mkdtemp(tmpl), *home = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
	char *ep0 = E.ai_endpoint, *m0 = E.ai_model; int p0 = E.ai_provider_type;
	if (!dir) return;
	setenv("HOME", dir, 1);
	E.ai_endpoint = NULL; E.ai_model = NULL;
	long later = hk_time_unix() + 3600;
	if (!G_AI.history) clInitAI(&G_AI);

	creds_wipe(); clCredsLoad();
	ck(!strcmp(hkProviderTyped("openai"), "chatgpt") && !strcmp(hkProviderTyped("openai-api"), "openai"), "names: openai is the ChatGPT sign-in, openai-api the key");
	ck(!strcmp(hkProviderTyped("chatgpt"), "chatgpt") && !strcmp(hkProviderTyped("claude-api"), "anthropic-api"), "names: the old words still work");
	creds_row("openai", "sk-FAKE-one", NULL, 0);
	ck(!strcmp(hkProviderTyped("openai"), "openai"), "names: with a key alone, openai means the key");
	ck(hkKeySaved("openai-api") && !hkSignedIn("openai"), "names: and only its own row says so");
	creds_row("chatgpt", "FAKE-jwt", "FAKE-refresh", later);
	ck(hkSignedIn("openai") && !strcmp(hkProviderTyped("openai"), "chatgpt"), "names: once signed in, openai is the sign-in");

	/* a key beside a sign-in, in either order */
	static const char *const both[] = { "anthropic", "nous" };
	for (int i = 0; i < 2; i++) for (int key_first = 0; key_first < 2; key_first++) {
		const char *p = both[i]; char api[32];
		snprintf(api, sizeof api, "%s-api", p);
		char file[PATH_MAX]; clCredsPath(file, sizeof file); unlink(file);     /* or the round before is read back */
		creds_wipe(); clCredsLoad();
		for (int step = 0; step < 2; step++) {
			hkApplyProviderAlias(p);
			free(E.ai_api_key); free(E.ai_oauth_refresh); free(E.ai_oauth_provider);
			int key = step != key_first;
			E.ai_api_key = strdup(key ? "FAKE-key" : "FAKE-access");
			E.ai_oauth_refresh = key ? NULL : strdup("FAKE-refresh");
			E.ai_oauth_provider = key ? NULL : strdup(p);
			E.ai_oauth_expires_at = key ? 0 : later;
			clCredsCaptureCurrent();
		}
		clCred *in = clCredPick(p), *k = clCredPick(api);
		ck(in && k && in != k && in->oauth_refresh && k->api_key && !strcmp(k->api_key, "FAKE-key"), "names: a sign-in and a key are saved side by side");
		ck(hkSignedIn(p) && hkKeySaved(api), "names: and both rows say so");
		clCredsRestoreFor(api);
		ck(E.ai_api_key && !strcmp(E.ai_api_key, "FAKE-key") && !E.ai_oauth_refresh && !strcmp(hkProviderShown(), api), "names: -api takes up the key");
		clCredsRestoreFor(p);
		ck(E.ai_oauth_refresh && E.ai_oauth_provider && !strcmp(hkProviderShown(), p), "names: the plain name the sign-in");
		G_AI.history_count = 0;
		char cmd[48]; snprintf(cmd, sizeof cmd, ":logout %s", api);
		hkHandleSlash(&G_AI, cmd);
		ck(E.ai_oauth_refresh && !hkKeySaved(api) && hkSignedIn(p), "names: logging out of the key leaves the sign-in");
	}
	creds_wipe(); clCredsLoad();
	creds_row("anthropic", "FAKE-key", NULL, 0);
	clCredsRestoreFor("anthropic");
	hkApplyProviderAlias("anthropic");
	ck(E.ai_api_key && !strcmp(hkProviderShown(), "anthropic-api"), "names: a key an older hako saved is found where it was, and called a key");

	/* the lists are one list */
	for (int i = 0; i < HK_NSIGNIN + HK_NKEYS; i++) {
		const char *id = i < HK_NSIGNIN ? HK_SIGNIN[i].id : HK_KEYS[i - HK_NSIGNIN].id;
		if (!strcmp(id, "api")) continue;
		const char *guess = hkProviderTyped(id);
		ck(hkParseProvider(guess) != AI_PROVIDER_NONE, "names: every row of the lists is a provider :provider takes");
	}
	creds_wipe();
	clCredsLoad();
	free(E.ai_endpoint); free(E.ai_model);
	E.ai_endpoint = ep0; E.ai_model = m0; E.ai_provider_type = p0;
	if (home) { setenv("HOME", home, 1); free(home); }
}

int main(int argc, char **argv) {
	if (argc > 2 && !strcmp(argv[2], "--serve")) return fake_hakm(argv[1]);
	static char self_buf[PATH_MAX];                 /* before the tests move to their own folders */
	if (realpath(argv[0], self_buf)) self_exe = self_buf;
	if (argc == 5 && !strcmp(argv[1], "relay")) {
		relay_tests(argv[2], argv[3], argv[4]);
		printf(fails ? "%d FAILURES\n" : "relay tests passed\n", fails);
		return fails ? 1 : 0;
	}
	/* A throwaway HOME: the tests grant project trust and write state, and doing
	   that under the real one left a ~/.hako/projects entry per temp dir, forever. */
	char home_tmpl[] = "/tmp/hakotesthomeXXXXXX";
	char *test_home = mkdtemp(home_tmpl);
	if (test_home) setenv("HOME", test_home, 1);
	setenv("HAKO_UPDATE_CHECK", "0", 1);   /* no GitHub calls from a test */
	/* --- matcher --- */
	struct { const char *pat, *str; int want; } m[] = {
		{"*.c",        "hako.c",        1},
		{"*.c",        "a/hako.c",      0},   /* '*' must not cross a slash */
		{"**/*.c",     "a/b/hako.c",    1},
		{"**/*.c",     "hako.c",        1},   /* leading ** matches zero dirs */
		{"src/*.c",    "src/x.c",       1},
		{"src/*.c",    "src/d/x.c",     0},
		{"?ako.c",     "hako.c",        1},
		{"?ako.c",     "hhako.c",       0},
		{"*",          "x",             1},
		{"*",          "a/x",           0},
		{"**",         "a/x",           1},
		{"hako.c",     "hako.c",        1},
		{"hako.c",     "hako.cc",       0},
		{"*test*",     "my_test_file",  1},
		{NULL, NULL, 0}
	};
	for (int i = 0; m[i].pat; i++) {
		int got = hkGlobMatch(m[i].pat, m[i].str);
		if (got != m[i].want) {
			printf("FAIL glob %s vs %s -> %d want %d\n", m[i].pat, m[i].str, got, m[i].want);
			fails++;
		}
	}
	/* basename rule: a pattern with no '/' matches the file name alone */
	ck(hkPathMatch("*.c", "deep/nested/hako.c") == 1, "hkPathMatch basename");
	ck(hkPathMatch("src/*.c", "deep/hako.c") == 0, "hkPathMatch rooted");

	/* --- a real tree --- */
	char tmpl[] = "/tmp/hakotestXXXXXX";
	char *root = mkdtemp(tmpl);
	ck(root != NULL, "mkdtemp");
	if (!root) return 1;
	char cmd[1024];
	snprintf(cmd, sizeof(cmd),
		"mkdir -p %s/src %s/node_modules/junk %s/.git/objects && "
		"printf 'int alpha(void);\\nint beta(void);\\n' > %s/src/a.c && "
		"printf 'void alpha(void){}\\n' > %s/src/b.c && "
		"printf 'ALPHA in caps\\n' > %s/README.md && "
		"printf 'alpha should not be found\\n' > %s/node_modules/junk/skip.c && "
		"printf 'alpha in git\\n' > %s/.git/objects/skip.c && "
		"printf 'bin\\0\\0alpha\\n' > %s/blob.bin",
		root, root, root, root, root, root, root, root, root);
	ck(system(cmd) == 0, "fixture");
	ck(chdir(root) == 0, "chdir");

	char *g = hkToolGlob("{\"pattern\":\"*.c\"}");
	ckstr(g, "src/a.c", "glob finds src/a.c");
	ckstr(g, "src/b.c", "glob finds src/b.c");
	ck(strstr(g, "node_modules") == NULL, "glob skips node_modules");
	ck(strstr(g, ".git") == NULL, "glob skips .git");
	free(g);

	char *r = hkToolGrep("{\"pattern\":\"alpha\"}");
	ckstr(r, "src/a.c:1:", "grep hits a.c line 1");
	ckstr(r, "src/b.c:1:", "grep hits b.c line 1");
	ck(strstr(r, "node_modules") == NULL, "grep skips node_modules");
	ck(strstr(r, "blob.bin") == NULL, "grep skips binary");
	ck(strstr(r, "README.md") == NULL, "grep is case-sensitive by default");
	free(r);

	r = hkToolGrep("{\"pattern\":\"alpha\",\"ignore_case\":1}");
	ckstr(r, "README.md:1:", "grep ignore_case finds ALPHA");
	free(r);

	r = hkToolGrep("{\"pattern\":\"caps\",\"glob\":\"*.md\"}");
	ckstr(r, "README.md", "grep glob filter");
	ck(strstr(r, "src/a.c") == NULL, "grep glob filter excludes .c");
	free(r);

	r = hkToolGrep("{\"pattern\":\"al*ha\"}");
	ckstr(r, "src/a.c", "grep wildcard pattern");
	free(r);

	r = hkToolGrep("{\"pattern\":\"zzzznothing\"}");
	ckstr(r, "no matches", "grep miss reports cleanly");
	free(r);

	/* path jail: a multi-segment absolute path resolves outside and is refused;
	   a single-segment one is re-rooted into the project by hkResolveInProject,
	   which is contained, so it must simply report that it is not there. */
	r = hkToolGrep("{\"pattern\":\"x\",\"path\":\"/etc/ssl\"}");
	ckstr(r, "outside project", "grep refuses an absolute path");
	free(r);
	r = hkToolGrep("{\"pattern\":\"x\",\"path\":\"nope\"}");
	ckstr(r, "not a directory", "grep names a missing directory");
	free(r);
	r = hkToolGrep("{\"pattern\":\"alpha\",\"path\":\"src/a.c\"}");
	ckstr(r, "src/a.c:1:", "grep on a file path searches that file");
	ck(r && strstr(r, "src/b.c") == NULL, "grep on a file path searches only that file");
	free(r);
	char *g2 = hkToolGlob("{\"pattern\":\"*\",\"path\":\"nope\"}");
	ckstr(g2, "not a directory", "glob names a missing directory");
	free(g2);

	/* --- url safety --- */
	ck(hkUrlSafe("https://example.com/a?b=1&c=2") == 1, "url plain ok");
	ck(hkUrlSafe("http://x.dev/p") == 1, "url http ok");
	ck(hkUrlSafe("file:///etc/passwd") == 0, "url scheme rejected");
	ck(hkUrlSafe("https://x.com/'; rm -rf ~; echo '") == 0, "url quote rejected");
	ck(hkUrlSafe("https://x.com/`id`") == 0, "url backtick rejected");
	ck(hkUrlSafe("https://x.com/a b") == 0, "url space rejected");

	/* --- html stripping --- */
	char *t = hkHtmlToText("<html><head><style>p{color:red}</style>"
	                       "<script>var x='<b>no</b>';</script></head>"
	                       "<body><h1>Title</h1><p>Hello &amp; welcome</p>"
	                       "<div>second</div></body></html>");
	ckstr(t, "Title", "html keeps text");
	ckstr(t, "Hello & welcome", "html decodes entity");
	ck(strstr(t, "color:red") == NULL, "html drops style body");
	ck(strstr(t, "var x") == NULL, "html drops script body");
	free(t);

	if (chdir("/tmp") == 0) { snprintf(cmd, sizeof(cmd), "rm -rf %s", root); if (system(cmd)) {} }

	dispatch_tests();
	diff_tests();
	pipe_tests();
	sse_tests();
	claude_key_tests();
	compact_tests();
	refold_tests();
	replace_tests();
	fuzz_found_tests();
	engine_pipe_tests();
	sanitizer_found_tests();
	reply_tag_tests();
	long_session_tests();
	stream_pipe_tests();
	limits_tests();
	resume_tests();
	secrets_at_rest_tests();
	creds_tests();
	names_tests();
	tokens_tests();
	skill_tests();
	context_file_tests();
	skill_roots_tests();
	tap_parse_tests();
	todo_tests();
	memory_tests();
	guard_tests();
	render_tests();
	orient_tests();
	orphan_tool_close_tests();
	stream_error_tests();
	paren_escape_tests();
	json_escape_scan_tests();
	stdin_claim_tests();
	rc_tests();
	rc_unified_tests();
	cmd_and_context_tests();
	env_probe_tests();
	status_tests();
	session_id_tests();
	json_unicode_tests();
	band_tests();
	oauth_verifier_tests();
	model_limit_tests();
	usage_tests();
	truncation_notice_tests();
	invoke_dialect_tests();
	qwen_xml_tests();
	read_range_tests();
	qwen35_frame_tests();
	shell_cut_tests();
	cost_tests();
	bar_meter_tests();
	turn_usage_tests();
	bar_climb_tests();
	capture_bar_tests();
	edit_text_tests();
	edit_whole_tests();
	inside_tests();
	outside_text_tests();
	mcp_wire_tests();
	mcp_tools_prompt_tests();
	read_key_tests();
	ring_pieces_tests();
	media_type_tests();
	stale_read_tests();
	models_stale_tests();
	limits_ask_tests();
	phone_shell_tests();
	slow_terminal_tests();
	sse_longline_tests();
	catalog_tests();
	ask_user_tests();
	bench_tests();
	trust_prompt_tests();
	link_tests();
	held_tests();
	device_name_tests();
	image_tests();
	shell_tests();
	fit_tests();
	paste_tests();
	crypto_tests();
	qr_tests();

	printf(fails ? "\n%d FAILURES\n" : "\nall tests passed\n", fails);
	if (test_home) {
		char rm[128];
		snprintf(rm, sizeof(rm), "rm -rf '%s'", test_home);
		if (chdir("/tmp") == 0 && system(rm)) {}
	}
	return fails ? 1 : 0;
}
