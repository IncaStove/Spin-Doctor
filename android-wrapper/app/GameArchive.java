// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.zip.*;

final class GameArchive {
    private static final Set<String> WING = new HashSet<>(Arrays.asList(
        "WING.DLL", "WINGDE.DLL", "WINGDIB.DRV", "WINGPAL.WND"));
    private static final Set<String> INI = new HashSet<>(Arrays.asList(
        "CONTROL.INI", "MOUSE.INI", "SYSTEM.INI", "WAVEMIX.INI", "WIN.INI"));
    private static final String CALIBRATION =
        "SVGA256.DRV640x480x8(0,12)v4.0.0.58-5D70-1.0.0.37="
        + "ECHGECHGECHGECHGDDFFDDFFDDHFDDHGZZZZZZZZZZZZZZZZDDFFFDFFDDFFDDFF1F";

    private static native void readUltimateIso(String path, Map<String, byte[]> files) throws IOException;

    static void prepareUltimateMedia(InputStream source, File scratch, OutputStream destination) throws IOException {
        BufferedInputStream buffered = new BufferedInputStream(source);
        final int signatureAt = 16 * 2048 + 1;
        byte[] header = new byte[signatureAt + 5];
        buffered.mark(header.length);
        int size = 0;
        while (size < header.length) {
            int count = buffered.read(header,size,header.length-size);
            if (count < 0) break;
            size += count;
        }
        buffered.reset();
        if (size >= 4 && header[0] == 'P' && header[1] == 'K') {
            prepareUltimate(buffered, destination);
            return;
        }
        if (size != header.length || !"CD001".equals(new String(header,signatureAt,5,StandardCharsets.US_ASCII)))
            throw new IOException("Choose the Ultimate Spin Doctor Windows ISO or a ZIP of its installed files.");

        File disc = File.createTempFile("ultimate-disc-", ".iso", scratch);
        try {
            try (OutputStream out = new BufferedOutputStream(new FileOutputStream(disc))) {
                byte[] block = new byte[65536];
                int remaining = 128 * 1024 * 1024;
                for (int count; (count = buffered.read(block)) != -1;) {
                    if (count > remaining) throw new IOException("The Ultimate ISO exceeds 128 MiB.");
                    remaining -= count;
                    out.write(block,0,count);
                }
            }
            Map<String,byte[]> files = new TreeMap<>();
            System.loadLibrary("spin_custom");
            readUltimateIso(disc.getAbsolutePath(),files);
            Set<String> seen = new HashSet<>();
            try (ZipOutputStream out = new ZipOutputStream(new BufferedOutputStream(destination))) {
                for (Map.Entry<String,byte[]> entry : files.entrySet()) {
                    String name = entry.getKey();
                    put(out, seen, (WING.contains(name) ? "WINDOWS/SYSTEM/" : "SPINDOC/") + name, entry.getValue());
                }
                finishUltimate(out,seen);
            }
        } finally {
            disc.delete();
        }
    }

    // Same DOS layout as tools/make-game-asset.py, with bounded reads.
    static void prepareUltimate(InputStream source, OutputStream destination) throws IOException {
        Set<String> seen = new HashSet<>();
        int remaining = 64 * 1024 * 1024;
        try (ZipInputStream zip = new ZipInputStream(new BufferedInputStream(source));
             ZipOutputStream out = new ZipOutputStream(new BufferedOutputStream(destination))) {
            for (ZipEntry e; (e = zip.getNextEntry()) != null; ) {
                byte[] bytes = readEntry(zip, Math.min(remaining, 8 * 1024 * 1024));
                remaining -= bytes.length;
                String path = e.getName().replace('\\','/').toUpperCase(Locale.ROOT);
                String name = path.substring(path.lastIndexOf('/') + 1);
                if (e.isDirectory() || !name.matches("[A-Z0-9_]{1,8}\\.[A-Z0-9]{1,3}") || name.equals("DOSBOX.BAT")) continue;
                put(out, seen, (WING.contains(name) ? "WINDOWS/SYSTEM/" : "SPINDOC/") + name, bytes);
            }
            finishUltimate(out,seen);
        }
    }

    private static void finishUltimate(ZipOutputStream out, Set<String> seen) throws IOException {
        for (String name : WING)
            if (!seen.contains("WINDOWS/SYSTEM/" + name)) throw new IOException("Missing " + name);
        for (String name : Arrays.asList("USD.EXE","LEVELS.CLL","CWXGRAFX.BIN","CWXTITLE.BIN"))
            if (!seen.contains("SPINDOC/" + name)) throw new IOException("Missing " + name);
        put(out, seen, "DOSBOX.BAT", ("@ECHO OFF\r\nPATH C:\\WINDOWS;C:\\WINDOWS\\SYSTEM\r\n"
            + "CD \\SPINDOC\r\nC:\\WINDOWS\\WIN.COM C:\\SPINDOC\\USD.EXE\r\n").getBytes(StandardCharsets.US_ASCII));
    }

    static void assemble(InputStream windows, InputStream gameFiles, OutputStream destination) throws IOException {
        assemble(windows, gameFiles, destination, false, false);
    }

    static void assemble(InputStream windows, InputStream gameFiles, OutputStream destination,
                         boolean installedRuntime, boolean installedGame) throws IOException {
        Set<String> seen = new HashSet<>();
        try (ZipInputStream runtime = new ZipInputStream(new BufferedInputStream(windows));
             ZipInputStream game = new ZipInputStream(new BufferedInputStream(gameFiles));
             ZipOutputStream output = new ZipOutputStream(new BufferedOutputStream(destination))) {
            int bytes = 0;
            for (ZipEntry entry; (entry = runtime.getNextEntry()) != null; ) {
                String path = entry.getName().toUpperCase(Locale.ROOT);
                String name = path.substring(path.lastIndexOf('/') + 1);
                byte[] payload = readEntry(runtime, 24 * 1024 * 1024 - bytes);
                bytes += payload.length;
                if (entry.isDirectory() || WING.contains(name)) continue;
                if (!installedRuntime && path.startsWith("INIBACK/") && INI.contains(name)) {
                    String text = new String(payload, StandardCharsets.ISO_8859_1)
                        .replace("D:\\WINDOWS", "C:\\WINDOWS").replace("d:\\windows", "c:\\windows");
                    if (name.equals("WIN.INI") && !text.contains(CALIBRATION)) {
                        text = text.replace("[WinG]\r\n", "[WinG]\r\n" + CALIBRATION + "\r\n");
                    }
                    put(output, seen, "WINDOWS/" + name, text.getBytes(StandardCharsets.ISO_8859_1));
                } else if (path.matches("WINDOWS/(SYSTEM/)?[A-Z0-9_.!$~+-]+") &&
                           (installedRuntime || !(path.equals("WINDOWS/" + name) && INI.contains(name)))) {
                    put(output, seen, path, payload);
                }
            }
            if (!seen.containsAll(Arrays.asList("WINDOWS/WIN.COM", "WINDOWS/PROGMAN.EXE",
                    "WINDOWS/SYSTEM.INI", "WINDOWS/WIN.INI", "WINDOWS/SYSTEM/SVGA256.DRV"))) {
                throw new IOException("Missing Windows files");
            }
            for (ZipEntry entry; (entry = game.getNextEntry()) != null; ) {
                String path = entry.getName();
                if (entry.isDirectory()) continue;
                if (installedGame && !path.startsWith("SPINDOC/") && !path.equals("DOSBOX.BAT")
                        && !(path.startsWith("WINDOWS/SYSTEM/") && WING.contains(path.substring(15)))) continue;
                put(output, seen, path, readEntry(game, 8 * 1024 * 1024));
            }
        }
    }

    static byte[] clockCalibration(byte[] input) {
        String text = new String(input, StandardCharsets.ISO_8859_1);
        String calibration = CALIBRATION.replace("-5D70-", "-5D72-");
        String key = calibration.substring(0, calibration.indexOf('=') + 1);
        text = text.replaceAll("(?m)^" + java.util.regex.Pattern.quote(key) + "[^\r\n]*", "");
        if (text.contains("[WinG]\r\n")) text = text.replace("[WinG]\r\n", "[WinG]\r\n" + calibration + "\r\n");
        else text += "\r\n[WinG]\r\n" + calibration + "\r\n";
        return text.getBytes(StandardCharsets.ISO_8859_1);
    }

    private static byte[] readEntry(InputStream stream, int limit) throws IOException {
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        byte[] buffer = new byte[8192];
        for (int n; (n = stream.read(buffer)) != -1; ) {
            if (n > limit - output.size()) throw new IOException("Runtime ZIP exceeds the size limit");
            output.write(buffer, 0, n);
        }
        return output.toByteArray();
    }

    private static void put(ZipOutputStream output, Set<String> seen, String name, byte[] data) throws IOException {
        if (!seen.add(name)) throw new IOException("Duplicate file: " + name);
        output.putNextEntry(new ZipEntry(name));
        output.write(data);
        output.closeEntry();
    }
}
