package org.buzzrecomp.game;

import android.content.Context;
import org.json.JSONObject;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Custom question packs (Question Studio's LANGPACKnnnn.edat, a stored ZIP)
 * in the prepared game's HDD: dev_hdd0/game/<title>/USRDIR/PACKnnnn/. The
 * checks follow Question Studio's installer (studio/src/pack_builder.cpp)
 * where they need no Lua or Huffman decoding: file name, custom number,
 * stored ZIP, the pack's scripts, and the number/language in every question
 * database. Category ranges are not compared; Studio picks distinct ones.
 * Packs are enabled or disabled in the game: Extras > Manage Quiz Packs.
 */
final class PackStore {
    static final Pattern NAME = Pattern.compile("^([A-Za-z]{3})PACK([0-9]{4})\\.edat$", Pattern.CASE_INSENSITIVE);
    // Quiz World titles BuzzPrepare supports; BCES00195 holds packs shared with Quiz TV.
    static final String[] TITLES = {"BCES00647", "BCES00644", "BCES00645", "BCES00440", "BCUS98209"};
    static final String SHARED_TITLE = "BCES00195";

    static final class Pack {
        final String language, title, fileName;
        final int number;
        final File file;
        Pack(String language, int number, String title, File file) {
            this.language = language; this.number = number; this.title = title; this.file = file;
            this.fileName = file.getName();
        }
        boolean custom() { return number >= 101; }
    }

    private final Context context;
    PackStore(Context context) { this.context = context.getApplicationContext(); }
    File runtime() { return new File(context.getFilesDir(), "runtime"); }
    private File index() { return new File(context.getFilesDir(), "packs.json"); }

    /** The prepared game's title ID, or null before the game is prepared. */
    String titleId() {
        String title = sfoString(new File(runtime(), "disc/PS3_GAME/PARAM.SFO"), "TITLE_ID");
        if (title != null) for (String known : TITLES) if (known.equals(title)) return title;
        File[] games = new File(runtime(), "dev_hdd0/game").listFiles();
        if (games != null) for (File game : games) for (String known : TITLES)
            if (known.equals(game.getName())) return known;
        return null;
    }
    private File usrdir(String title) { return new File(runtime(), "dev_hdd0/game/" + title + "/USRDIR"); }

    List<Pack> list() {
        List<Pack> result = new ArrayList<>();
        String title = titleId();
        if (title == null) return result;
        for (String owner : new String[] {title, SHARED_TITLE}) {
            File[] folders = usrdir(owner).listFiles();
            if (folders == null) continue;
            for (File folder : folders) {
                if (!folder.isDirectory() || !folder.getName().matches("(?i)PACK[0-9]{4}")) continue;
                File[] files = folder.listFiles();
                if (files == null) continue;
                for (File file : files) {
                    Matcher match = NAME.matcher(file.getName());
                    if (!match.matches() || !file.isFile()) continue;
                    int number = Integer.parseInt(match.group(2));
                    if (!folder.getName().equalsIgnoreCase("PACK" + match.group(2))) continue;
                    result.add(new Pack(match.group(1).toUpperCase(Locale.ROOT), number, owner, file));
                }
            }
        }
        result.sort((a, b) -> a.number != b.number ? Integer.compare(a.number, b.number) : a.language.compareTo(b.language));
        return result;
    }

    /** Source name the pack was installed from, if the launcher installed it. */
    String origin(Pack pack) {
        try {
            JSONObject json = new JSONObject(new String(Files.readAllBytes(index().toPath()), StandardCharsets.UTF_8));
            return json.optString(pack.fileName, "");
        } catch (Exception error) { return ""; }
    }
    private void remember(String fileName, String origin) {
        try {
            JSONObject json = index().isFile()
                ? new JSONObject(new String(Files.readAllBytes(index().toPath()), StandardCharsets.UTF_8)) : new JSONObject();
            if (origin == null) json.remove(fileName); else json.put(fileName, origin);
            Files.write(index().toPath(), json.toString(1).getBytes(StandardCharsets.UTF_8));
        } catch (Exception ignored) { }
    }

    interface Progress { void bytes(long done, long total); }

    /** A verified pack waiting in the app's staging file, ready to be placed. */
    static final class Staged {
        final File file;
        final String language, fileName, origin;
        final int number;
        final Pack replaces;
        Staged(File file, String language, int number, String origin, Pack replaces) {
            this.file = file; this.language = language; this.number = number; this.origin = origin; this.replaces = replaces;
            this.fileName = language + "PACK" + String.format(Locale.ROOT, "%04d", number) + ".edat";
        }
    }

    /** Copies and checks a pack; install() then places it (after the user confirms a replacement). */
    Staged stage(InputStream input, String displayName, long size, Progress progress) throws IOException {
        Matcher match = NAME.matcher(displayName == null ? "" : displayName.trim());
        if (!match.matches())
            throw new IOException("A question pack file is named like POLPACK0103.edat (language, PACK, four digits). This file is \"" + displayName + "\".");
        String language = match.group(1).toUpperCase(Locale.ROOT);
        int number = Integer.parseInt(match.group(2));
        if (number < 101) throw new IOException("Packs 1-100 are the game's own downloadable packs. Custom packs use numbers from 101.");
        String title = titleId();
        if (title == null) throw new IOException("Prepare the game first.");
        File staging = new File(context.getFilesDir(), "pack-staging.edat");
        staging.delete();
        try {
            byte[] head = new byte[4];
            long done = 0;
            try (OutputStream out = new FileOutputStream(staging)) {
                byte[] buffer = new byte[1 << 16];
                int count;
                while ((count = input.read(buffer)) > 0) {
                    if (done < 4) System.arraycopy(buffer, 0, head, (int) done, (int) Math.min(4 - done, count));
                    out.write(buffer, 0, count);
                    done += count;
                    if (progress != null) progress.bytes(done, size);
                }
            }
            if (head[0] == 'N' && head[1] == 'P' && head[2] == 'D' && head[3] == 0)
                throw new IOException("This is an encrypted PlayStation Store pack. Install it with Question Studio on PC, which can use its license.");
            if (head[0] != 'P' || head[1] != 'K')
                throw new IOException("This is not a Question Studio pack (expected a ZIP archive).");
            verify(staging, language, number);
            Pack replaces = null;
            for (Pack pack : list()) {
                if (pack.number != number || !pack.language.equals(language)) continue;
                if (!pack.title.equals(title))
                    throw new IOException("Pack " + number + " (" + language + ") is already installed for the shared game data. Remove it with Question Studio first.");
                replaces = pack;
            }
            return new Staged(staging, language, number, displayName, replaces);
        } catch (IOException error) {
            staging.delete();
            throw error;
        }
    }

    Pack install(Staged staged) throws IOException {
        String title = titleId();
        if (title == null) throw new IOException("Prepare the game first.");
        File folder = new File(usrdir(title), "PACK" + String.format(Locale.ROOT, "%04d", staged.number));
        if (!folder.isDirectory() && !folder.mkdirs()) throw new IOException("Cannot create " + folder);
        File destination = new File(folder, staged.fileName);
        // Same file system: the rename replaces the old pack in one step.
        if (!staged.file.renameTo(destination)) {
            staged.file.delete();
            throw new IOException("Cannot place the pack in the game data.");
        }
        remember(staged.fileName, staged.origin);
        return new Pack(staged.language, staged.number, title, destination);
    }

    void discard(Staged staged) { staged.file.delete(); }

    boolean remove(Pack pack) {
        if (!pack.custom()) return false;
        boolean removed = pack.file.delete();
        File folder = pack.file.getParentFile();
        String[] left = folder.list();
        if (left != null && left.length == 0) folder.delete();
        if (removed) remember(pack.fileName, null);
        return removed;
    }

    private static void verify(File file, String language, int number) throws IOException {
        boolean register = false, rounds = false;
        try (ZipFile zip = new ZipFile(file)) {
            Enumeration<? extends ZipEntry> entries = zip.entries();
            while (entries.hasMoreElements()) {
                ZipEntry entry = entries.nextElement();
                String name = entry.getName();
                if (entry.getMethod() != ZipEntry.STORED)
                    throw new IOException("The pack is compressed; the game reads only uncompressed (stored) packs. Rebuild it with Question Studio.");
                if (name.startsWith("/") || name.contains("..") || name.contains("\\"))
                    throw new IOException("The pack contains an invalid path: " + name);
                if (name.equalsIgnoreCase(language + "/SCRIPTS/register.clu")) register = true;
                if (name.regionMatches(true, 0, language + "/ROUNDS/", 0, language.length() + 8) && name.toLowerCase(Locale.ROOT).endsWith(".qak")) {
                    rounds = true;
                    byte[] header = new byte[0x178];
                    try (InputStream in = zip.getInputStream(entry)) {
                        int read = 0, count;
                        while (read < header.length && (count = in.read(header, read, header.length - read)) > 0) read += count;
                        if (read < header.length) throw new IOException("A question database in the pack is damaged.");
                    }
                    int packNumber = (header[18] & 255) | (header[19] & 255) << 8;
                    String packLanguage = new String(header, 0x174, 3, StandardCharsets.US_ASCII);
                    if (packNumber != number || !packLanguage.equalsIgnoreCase(language))
                        throw new IOException("The file name says pack " + number + " (" + language + "), but its questions belong to pack "
                            + packNumber + " (" + packLanguage + "). Keep the file name Question Studio gave it.");
                }
            }
        } catch (java.util.zip.ZipException error) {
            throw new IOException("The pack archive is damaged: " + error.getMessage());
        }
        if (!register || !rounds)
            throw new IOException("The archive has no " + language + " question pack in it (scripts or questions missing). Is the language in the file name right?");
    }

    /** Reads one string value from a PARAM.SFO. */
    static String sfoString(File file, String key) {
        try {
            byte[] data = Files.readAllBytes(file.toPath());
            if (data.length < 20 || data[0] != 0 || data[1] != 'P' || data[2] != 'S' || data[3] != 'F') return null;
            int keys = u32(data, 8), values = u32(data, 12), count = u32(data, 16);
            for (int i = 0; i < count && 20 + i * 16 + 16 <= data.length; i++) {
                int at = 20 + i * 16;
                int keyStart = keys + (data[at] & 255 | (data[at + 1] & 255) << 8);
                int end = keyStart;
                while (end < data.length && data[end] != 0) end++;
                if (!new String(data, keyStart, end - keyStart, StandardCharsets.US_ASCII).equals(key)) continue;
                int length = u32(data, at + 4), offset = values + u32(data, at + 12);
                while (length > 0 && data[offset + length - 1] == 0) length--;
                return new String(data, offset, length, StandardCharsets.UTF_8);
            }
        } catch (Exception ignored) { }
        return null;
    }
    private static int u32(byte[] d, int at) {
        return (d[at] & 255) | (d[at + 1] & 255) << 8 | (d[at + 2] & 255) << 16 | (d[at + 3] & 255) << 24;
    }

    static String languageName(String code) {
        switch (code) {
            case "POL": return "Polish";
            case "ENG": case "UKE": return "English";
            case "GER": case "DEU": return "German";
            case "FRE": case "FRA": return "French";
            case "ITA": return "Italian";
            case "SPA": case "ESP": return "Spanish";
            case "DUT": case "NLD": return "Dutch";
            case "POR": return "Portuguese";
            case "SWE": return "Swedish";
            case "NOR": return "Norwegian";
            case "DAN": return "Danish";
            case "FIN": return "Finnish";
            case "GRE": return "Greek";
            case "CZE": return "Czech";
            case "RUS": return "Russian";
            default: return code;
        }
    }
}
