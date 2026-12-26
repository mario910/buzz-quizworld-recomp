package org.buzzrecomp.game;

import android.app.ActivityManager;
import android.content.Context;
import android.content.pm.PackageInfo;
import org.json.JSONArray;
import org.json.JSONObject;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * Builds files/game/libbuzzgame.so on the device (split builds).
 *
 * The APK carries clang and lld as libclang.so / liblld.so in the native
 * library directory (the only app location Android lets an app execute), and
 * assets/buzz-module-kit.zip: repository headers and version-specific port
 * sources (src/), the NDK sysroot and clang resources, and one recipe per game
 * version (recipes/FAMILY.json, written by tools/android/module_recipe.py from
 * the exact CMake compile commands). The workspace BuzzPrepare generated from
 * the user's game supplies everything else.
 */
final class ModuleBuilder {
    interface Listener {
        void stage(String text);
        void progress(int done, int total);
        void log(String line);
    }

    static final class BuildException extends Exception {
        BuildException(String message) { super(message); }
    }

    private final Context context;
    private final Listener listener;
    private volatile boolean cancelled;

    ModuleBuilder(Context context, Listener listener) {
        this.context = context;
        this.listener = listener;
    }

    void cancel() { cancelled = true; }

    static File gameDir(Context context) { return new File(context.getFilesDir(), "game"); }
    static File workspaceDir(Context context) { return new File(context.getFilesDir(), "workspace"); }

    /** Identity of the installed shell; a module built against another one is rebuilt. */
    static String shellStamp(Context context) {
        try {
            PackageInfo info = context.getPackageManager().getPackageInfo(context.getPackageName(), 0);
            return info.getLongVersionCode() + ":" + info.lastUpdateTime;
        } catch (Exception error) {
            return "unknown";
        }
    }

    /** The module manifest when the module matches this shell, else null. */
    static JSONObject currentModule(Context context) {
        File manifest = new File(gameDir(context), "module.json");
        File module = new File(gameDir(context), "libbuzzgame.so");
        if (!manifest.isFile() || !module.isFile()) return null;
        try {
            JSONObject json = new JSONObject(read(manifest));
            return shellStamp(context).equals(json.optString("shell")) ? json : null;
        } catch (Exception error) {
            return null;
        }
    }

    static String read(File file) throws IOException {
        return new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8);
    }

    private static void write(File file, String text) throws IOException {
        Files.write(file.toPath(), text.getBytes(StandardCharsets.UTF_8));
    }

    private static void deleteTree(File file) {
        File[] children = file.listFiles();
        if (children != null) for (File child : children) deleteTree(child);
        file.delete();
    }

    private void check() throws BuildException {
        if (cancelled) throw new BuildException("Cancelled.");
    }

    /** Unpacks the module kit once per installed APK. */
    File kit() throws IOException, BuildException {
        File kit = new File(context.getFilesDir(), "module-kit");
        File stamp = new File(kit, ".stamp");
        String current = shellStamp(context);
        if (stamp.isFile() && read(stamp).equals(current)) return kit;
        listener.stage("Unpacking the compiler files");
        deleteTree(kit);
        if (!kit.mkdirs()) throw new IOException("Cannot create " + kit);
        String root = kit.getCanonicalPath() + File.separator;
        try (ZipInputStream zip = new ZipInputStream(new BufferedInputStream(
                context.getAssets().open("buzz-module-kit.zip"), 1 << 16))) {
            byte[] buffer = new byte[1 << 16];
            for (ZipEntry entry; (entry = zip.getNextEntry()) != null; ) {
                check();
                File out = new File(kit, entry.getName());
                if (!out.getCanonicalPath().startsWith(root)) throw new IOException("Bad kit entry " + entry.getName());
                if (entry.isDirectory()) { out.mkdirs(); continue; }
                out.getParentFile().mkdirs();
                try (OutputStream stream = new FileOutputStream(out)) {
                    for (int n; (n = zip.read(buffer)) > 0; ) stream.write(buffer, 0, n);
                }
            }
        }
        write(stamp, current);
        return kit;
    }

    private String expand(String arg, File kit, File workspace, File gen) {
        return arg.replace("@WS@", workspace.getAbsolutePath())
                  .replace("@SRC@", new File(kit, "src").getAbsolutePath())
                  .replace("@SYSROOT@", new File(kit, "sysroot").getAbsolutePath())
                  .replace("@GEN@", gen.getAbsolutePath());
    }

    private void run(List<String> command, File log) throws IOException, InterruptedException, BuildException {
        Process process = new ProcessBuilder(command).redirectErrorStream(true).redirectOutput(log).start();
        while (!process.waitFor(250, java.util.concurrent.TimeUnit.MILLISECONDS)) {
            if (cancelled) { process.destroyForcibly(); throw new BuildException("Cancelled."); }
        }
        if (process.exitValue() != 0) {
            String text = read(log);
            if (text.length() > 4000) text = text.substring(text.length() - 4000);
            throw new BuildException(new File(command.get(command.size() - 1)).getName() + " failed:\n" + text);
        }
    }

    /** Parallel compiles that fit in memory: ~0.8 GB per translation unit at peak. */
    private int jobs() {
        ActivityManager manager = (ActivityManager) context.getSystemService(Context.ACTIVITY_SERVICE);
        ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo();
        manager.getMemoryInfo(memory);
        int byMemory = (int) Math.max(1, (memory.availMem - (1L << 30)) / (800L << 20));
        int byCores = Math.max(1, Runtime.getRuntime().availableProcessors() - 2);
        return Math.max(1, Math.min(6, Math.min(byMemory, byCores)));
    }

    // v0.3.31 persisted a 1.02-only lookup in prepared 1.00 workspaces (#95).
    // Match bindDiscHost in BuzzPrepare without rewriting the user's workspace.
    static File frontendForBuild(String family, File source, File gen) throws IOException {
        if (!"quizworld-eu100".equals(family) && !"quizworld-us100".equals(family)) return source;
        String frontend = read(source);
        String lookup = "func_002C51E0(call)";
        if (!frontend.contains(lookup)) return source;
        File copy = new File(gen, "frontend_policy.cpp");
        write(copy, frontend.replace(lookup, "call->gpr[3]=0"));
        return copy;
    }

    /** Compiles and links the module for the workspace; returns its manifest. */
    JSONObject build(File workspace) throws Exception {
        JSONObject generation = new JSONObject(read(new File(workspace, "analysis/game-generation.json")));
        String family = generation.getString("family");
        File kit = kit();
        File recipeFile = new File(kit, "recipes/" + family + ".json");
        if (!recipeFile.isFile()) throw new BuildException("This app cannot build " + family + ".");
        JSONObject recipe = new JSONObject(read(recipeFile));
        if (!recipe.getString("elf_sha256").equals(generation.getString("elf_sha256")))
            throw new BuildException("The prepared game does not match this app's " + family + " recipe.");

        File work = new File(context.getFilesDir(), "module-build");
        deleteTree(work);
        File objects = new File(work, "obj"), logs = new File(work, "logs"), gen = new File(work, "gen");
        if (!objects.mkdirs() || !logs.mkdirs() || !gen.mkdirs()) throw new IOException("Cannot create " + work);
        String libraries = context.getApplicationInfo().nativeLibraryDir;
        String clang = libraries + "/libclang.so", lld = libraries + "/liblld.so";
        String resources = new File(kit, "lib/clang/21").getAbsolutePath();

        JSONArray sets = recipe.getJSONArray("flag_sets");
        JSONArray units = recipe.getJSONArray("units");
        List<List<String>> commands = new ArrayList<>();
        List<File> outputs = new ArrayList<>();
        for (int i = 0; i < units.length(); i++) {
            JSONObject unit = units.getJSONObject(i);
            String source;
            if ("family".equals(unit.optString("generated"))) {
                File file = new File(gen, "buzz_game_family.c");
                write(file, "const char buzz_game_family[] = \"" + family + "\";\n");
                source = file.getAbsolutePath();
            } else {
                source = expand(unit.getString("source"), kit, workspace, gen);
                if (!new File(source).isFile()) throw new BuildException("Missing prepared source " + source);
                if ("@WS@/analysis/host-disc100/port/frontend_policy.cpp".equals(unit.getString("source")))
                    source = frontendForBuild(family, new File(source), gen).getAbsolutePath();
            }
            List<String> command = new ArrayList<>();
            command.add(clang);
            command.add("-resource-dir");
            command.add(resources);
            JSONArray flags = sets.getJSONArray(unit.getInt("flags"));
            for (int f = 0; f < flags.length(); f++) command.add(expand(flags.getString(f), kit, workspace, gen));
            File object = new File(objects, String.format("%03d.o", i));
            command.add("-c");
            command.add("-o");
            command.add(object.getAbsolutePath());
            command.add(source);
            commands.add(command);
            outputs.add(object);
        }

        int jobs = jobs();
        listener.stage("Compiling the game (" + commands.size() + " parts, " + jobs + " at a time)");
        listener.progress(0, commands.size());
        AtomicInteger done = new AtomicInteger();
        ExecutorService pool = Executors.newFixedThreadPool(jobs);
        long start = System.nanoTime();
        try {
            List<Future<?>> futures = new ArrayList<>();
            for (int i = 0; i < commands.size(); i++) {
                final List<String> command = commands.get(i);
                final File log = new File(logs, String.format("%03d.log", i));
                futures.add(pool.submit(() -> {
                    run(command, log);
                    listener.progress(done.incrementAndGet(), commands.size());
                    return null;
                }));
            }
            for (Future<?> future : futures) {
                try {
                    future.get();
                } catch (java.util.concurrent.ExecutionException error) {
                    cancelled = true;
                    Throwable cause = error.getCause();
                    if (cause instanceof Exception) throw (Exception) cause;
                    throw error;
                }
            }
        } finally {
            pool.shutdownNow();
        }
        listener.log(String.format("Compiled %d parts in %.0f s.", commands.size(), (System.nanoTime() - start) / 1e9));

        listener.stage("Linking the game");
        File sysroot = new File(kit, "sysroot/usr/lib/aarch64-linux-android");
        String api = new File(sysroot, "29").getAbsolutePath();
        String runtime = new File(kit, "lib/clang/21/lib/aarch64-none-linux-android29").getAbsolutePath();
        File staged = new File(work, "libbuzzgame.so");
        File response = new File(work, "objects.rsp");
        StringBuilder list = new StringBuilder();
        for (File object : outputs) list.append(object.getAbsolutePath()).append('\n');
        write(response, list.toString());
        // The NDK clang driver's link line for -shared -static-libstdc++ (API 29).
        List<String> link = new ArrayList<>(java.util.Arrays.asList(lld, "-flavor", "gnu",
            "-EL", "--fix-cortex-a53-843419", "-z", "now", "-z", "relro", "-z", "max-page-size=16384",
            "--use-android-relr-tags", "--pack-dyn-relocs=relr", "--hash-style=gnu", "--eh-frame-hdr",
            "-m", "aarch64linux", "-shared", "-o", staged.getAbsolutePath(), api + "/crtbegin_so.o",
            "-L" + libraries, "-L" + api, "-L" + sysroot.getAbsolutePath(), "-soname", "libbuzzgame.so",
            "@" + response.getAbsolutePath(), "-lmain", "-llog",
            "-Bsymbolic-non-weak-functions", "--gc-sections", "--no-undefined", "--strip-debug",
            sysroot + "/libc++_static.a", sysroot + "/libc++abi.a", "-lm",
            runtime + "/libclang_rt.builtins.a", runtime + "/libunwind.a", "-ldl", "-lc",
            runtime + "/libclang_rt.builtins.a", runtime + "/libunwind.a", "-ldl", api + "/crtend_so.o"));
        run(link, new File(logs, "link.log"));

        File game = gameDir(context);
        if (!game.isDirectory() && !game.mkdirs()) throw new IOException("Cannot create " + game);
        File module = new File(game, "libbuzzgame.so");
        if (!staged.renameTo(module)) throw new IOException("Cannot install " + module);
        JSONObject manifest = new JSONObject()
            .put("family", family)
            .put("elf_sha256", generation.getString("elf_sha256"))
            .put("shell", shellStamp(context))
            .put("built", System.currentTimeMillis());
        write(new File(game, "module.json"), manifest.toString());
        deleteTree(work);
        listener.log(String.format("Game built in %.0f s.", (System.nanoTime() - start) / 1e9));
        return manifest;
    }
}
