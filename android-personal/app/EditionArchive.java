// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.zip.*;

/** Imports the Windows ClockWerx release, including its original CD installer. */
final class EditionArchive {
    private static final int MAX_FILE = 16 * 1024 * 1024;
    private static final Set<String> REQUIRED = new HashSet<>(Arrays.asList(
        "CLOCKWRX.EXE", "LEVELS.CLL", "CWXGRAFX.BIN", "CWXTITLE.BIN"));
    private static final Set<String> WING = new HashSet<>(Arrays.asList(
        "WING.DLL", "WINGDE.DLL", "WINGDIB.DRV", "WINGPAL.WND"));

    static void prepare(InputStream source, File scratch, OutputStream destination) throws IOException {
        Map<String,byte[]> files = new TreeMap<>();
        File disc = null;
        try (ZipInputStream zip = new ZipInputStream(new BufferedInputStream(source))) {
            int total = 0;
            for (ZipEntry entry; (entry = zip.getNextEntry()) != null;) {
                if (entry.isDirectory()) continue;
                String path = entry.getName().replace('\\','/').toUpperCase(Locale.ROOT);
                String name = path.substring(path.lastIndexOf('/') + 1);
                if (name.endsWith(".BIN") && !name.startsWith("CWX")) {
                    if (disc != null) throw new IOException("More than one disc");
                    disc = File.createTempFile("clock-disc-", ".bin", scratch);
                    try (OutputStream out = new FileOutputStream(disc)) {
                        byte[] buffer = new byte[65536];
                        long written = 0;
                        for (int n; (n = zip.read(buffer)) != -1;) {
                            written += n;
                            if (written > 900L * 1024 * 1024) throw new IOException("Disc too large");
                            out.write(buffer,0,n);
                        }
                    }
                } else if (accepted(name)) {
                    byte[] data = bytes(zip, MAX_FILE);
                    total += data.length;
                    if (total > 48 * 1024 * 1024) throw new IOException("Game ZIP too large");
                    add(files,name,data);
                }
            }
            if (disc != null) importDisc(disc,files);
            if (!files.keySet().containsAll(REQUIRED)) throw new IOException("Missing Windows ClockWerx files");
            try (ZipOutputStream out = new ZipOutputStream(new BufferedOutputStream(destination))) {
                for (Map.Entry<String,byte[]> entry : files.entrySet()) {
                    String name = entry.getKey();
                    out.putNextEntry(new ZipEntry((WING.contains(name) ? "WINDOWS/SYSTEM/" : "SPINDOC/") + name));
                    out.write(entry.getValue()); out.closeEntry();
                }
                out.putNextEntry(new ZipEntry("DOSBOX.BAT"));
                out.write(("@ECHO OFF\r\nPATH C:\\WINDOWS;C:\\WINDOWS\\SYSTEM\r\nCD \\SPINDOC\r\n"
                    + "C:\\WINDOWS\\WIN.COM C:\\SPINDOC\\CLOCKWRX.EXE\r\n").getBytes(StandardCharsets.US_ASCII));
                out.closeEntry();
            }
        } finally {
            if (disc != null) disc.delete();
        }
    }

    private static boolean accepted(String name) {
        return name.matches("(?:[0-9]{3,5}\\.BM[P_]|CLOCKWRX\\.(?:EXE|EX_|INI|IN_)|"
            + "CWX[A-Z]+\\.(?:BIN|BI_|DLL|DL_)|LEVELS\\.(?:CLL|CL_)|MAC2WIN\\.(?:DLL|DL_)|"
            + "SONG[A-Z]\\.(?:MID|MI_)|WING(?:DE|DIB|PAL)?\\.(?:DLL|DL_|DRV|DR_|WND|WN_))");
    }

    private static void add(Map<String,byte[]> files,String name,byte[] data) throws IOException {
        if (!accepted(name)) return;
        if (data.length >= 14 && data[0]=='S' && data[1]=='Z' && data[2]=='D' && data[3]=='D') {
            char last=(char)(data[9]&255);
            if (last == 0) {
                String extension = name.substring(name.lastIndexOf('.') + 1);
                String[] encoded = {"BM_", "EX_", "IN_", "BI_", "DL_", "CL_", "MI_", "DR_", "WN_"};
                String[] decoded = {"BMP", "EXE", "INI", "BIN", "DLL", "CLL", "MID", "DRV", "WND"};
                for (int i = 0; i < encoded.length; i++) if (extension.equals(encoded[i])) last=decoded[i].charAt(2);
            }
            if (!(last>='A'&&last<='Z') && !(last>='a'&&last<='z')) throw new IOException("Invalid compressed name");
            name=name.substring(0,name.length()-1)+Character.toUpperCase(last);
            data=expand(data);
        }
        if (files.put(name,data)!=null) throw new IOException("Duplicate ClockWerx file");
    }

    static byte[] expand(byte[] input) throws IOException {
        if (input.length<14 || input[8]!='A') throw new IOException("Unsupported installer compression");
        int size=little(input,10);
        if (size<0 || size>MAX_FILE) throw new IOException("Expanded file too large");
        byte[] output=new byte[size], ring=new byte[4096];
        Arrays.fill(ring,(byte)32);
        int cursor=4080, pos=14, count=0;
        while(count<size) {
            if(pos>=input.length)throw new IOException("Truncated compressed file");
            int flags=input[pos++]&255;
            for(int bit=0;bit<8&&count<size;bit++) {
                if((flags&(1<<bit))!=0) {
                    if(pos>=input.length)throw new IOException("Truncated literal");
                    byte value=input[pos++];
                    output[count++]=value;ring[cursor]=value;cursor=(cursor+1)&4095;
                } else {
                    if(pos+1>=input.length)throw new IOException("Truncated match");
                    int low=input[pos++]&255,high=input[pos++]&255;
                    int offset=low|((high&240)<<4),length=(high&15)+3;
                    if(length>size-count)throw new IOException("Invalid match length");
                    for(int i=0;i<length;i++) {
                        byte value=ring[(offset+i)&4095];
                        output[count++]=value;ring[cursor]=value;cursor=(cursor+1)&4095;
                    }
                }
            }
        }
        return output;
    }

    private static void importDisc(File disc,Map<String,byte[]> files) throws IOException {
        try(RandomAccessFile in=new RandomAccessFile(disc,"r")) {
            int sector=2352,skip=16;
            byte[] pvd=sectorBytes(in,16*2048L,2048,sector,skip);
            if (!new String(pvd,1,5,StandardCharsets.US_ASCII).equals("CD001"))
                throw new IOException("Expected the ClockWerx PC CD");
            byte[] root=sectorBytes(in,(long)little(pvd,158)*2048,little(pvd,166),sector,skip);
            int total=0;
            for(int pos=0;pos<root.length;) {
                int length=root[pos]&255;
                if(length==0){pos=(pos/2048+1)*2048;continue;}
                if(length<34 || pos+length>root.length)throw new IOException("Invalid CD directory");
                int nameSize=root[pos+32]&255;
                if(33+nameSize>length)throw new IOException("Invalid CD name");
                String name=new String(root,pos+33,nameSize,StandardCharsets.US_ASCII).split(";")[0].toUpperCase(Locale.ROOT);
                if((root[pos+25]&2)==0&&accepted(name)) {
                    int size=little(root,pos+10);
                    if(size<0||size>MAX_FILE||(total+=size)>48*1024*1024)throw new IOException("CD payload too large");
                    add(files,name,sectorBytes(in,(long)little(root,pos+2)*2048,size,sector,skip));
                }
                pos+=length;
            }
        }
    }

    private static byte[] sectorBytes(RandomAccessFile in,long offset,int size,int sector,int skip) throws IOException {
        if(size<0||size>MAX_FILE)throw new IOException("Invalid CD extent");
        byte[] result=new byte[size];int pos=0;
        while(pos<size) {
            int within=(int)(offset%2048),count=Math.min(size-pos,2048-within);
            in.seek(offset/2048*sector+skip+within);in.readFully(result,pos,count);
            pos+=count;offset+=count;
        }
        return result;
    }

    private static int little(byte[] data,int offset) {
        return (data[offset]&255)|((data[offset+1]&255)<<8)|((data[offset+2]&255)<<16)|((data[offset+3]&255)<<24);
    }

    private static byte[] bytes(InputStream in,int limit) throws IOException {
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        byte[] buffer=new byte[8192];
        for(int n;(n=in.read(buffer))!=-1;) {
            if(out.size()+n>limit)throw new IOException("File too large");
            out.write(buffer,0,n);
        }
        return out.toByteArray();
    }

    static void combineInstalled(InputStream installedWindows,InputStream game,OutputStream destination) throws IOException {
        Map<String,byte[]> entries=new TreeMap<>();
        for(int pass=0;pass<2;pass++) {
            try(ZipInputStream zip=new ZipInputStream(new BufferedInputStream(pass==0?installedWindows:game))) {
                int total=0;
                for(ZipEntry entry;(entry=zip.getNextEntry())!=null;) {
                    String name=entry.getName();
                    if(entry.isDirectory()||(pass==0&&!name.startsWith("WINDOWS/")))continue;
                    if(!name.matches("(?:WINDOWS/(?:SYSTEM/)?|SPINDOC/)[A-Z0-9_.!$~+-]+")&&!name.equals("DOSBOX.BAT"))
                        throw new IOException("Invalid game path");
                    if (pass == 1 && name.startsWith("WINDOWS/SYSTEM/")
                        && WING.contains(name.substring(name.lastIndexOf('/')+1)) && entries.containsKey(name))
                        continue;
                    byte[] data=bytes(zip,MAX_FILE);total+=data.length;
                    if(total>64*1024*1024)throw new IOException("Archive too large");
                    if (name.equals("WINDOWS/WIN.INI")) data=GameArchive.clockCalibration(data);
                    entries.put(name,data);
                }
            }
        }
        if(!entries.containsKey("WINDOWS/WIN.COM")||!entries.containsKey("SPINDOC/CLOCKWRX.EXE"))
            throw new IOException("Missing runtime or game");
        try(ZipOutputStream out=new ZipOutputStream(destination)) {
            for(Map.Entry<String,byte[]> e:entries.entrySet()) {
                out.putNextEntry(new ZipEntry(e.getKey()));out.write(e.getValue());out.closeEntry();
            }
        }
    }
}
