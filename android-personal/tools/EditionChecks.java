package org.spindoctor;
import java.io.*;
import java.util.*;
import java.util.zip.*;
class EditionChecks {
 static void check(boolean good,String why){if(!good)throw new AssertionError(why);}
 static Map<String,byte[]> entries(byte[] bytes)throws Exception{
  Map<String,byte[]> files=new TreeMap<>();
  try(ZipInputStream z=new ZipInputStream(new ByteArrayInputStream(bytes))){
   for(ZipEntry e;(e=z.getNextEntry())!=null;){
    ByteArrayOutputStream out=new ByteArrayOutputStream();byte[] buffer=new byte[8192];
    for(int n;(n=z.read(buffer))!=-1;)out.write(buffer,0,n);
    files.put(e.getName(),out.toByteArray());
   }
  }return files;
 }
 public static void main(String[] args)throws Exception{
  byte[] prepared=java.nio.file.Files.readAllBytes(new File(args[0]).toPath());
  Map<String,byte[]> original=entries(prepared);
  check(original.get("SPINDOC/CLOCKWRX.EXE").length==239792,"Release executable");
  ByteArrayOutputStream rebuilt=new ByteArrayOutputStream();
  EditionArchive.prepare(new ByteArrayInputStream(prepared),new File(args[1]),rebuilt);
  Map<String,byte[]> repacked=entries(rebuilt.toByteArray());
  check(original.keySet().equals(repacked.keySet()),"ZIP import lost files");
  for(String n:original.keySet())check(Arrays.equals(original.get(n),repacked.get(n)),"Import changed "+n);
  try{
   EditionArchive.prepare(new ByteArrayInputStream(new byte[0]),new File(args[1]),new ByteArrayOutputStream());
   throw new AssertionError("Accepted empty game");
  }catch(IOException expected){}
  byte[] bad=new byte[14];bad[8]='A';bad[10]=100;
  try{EditionArchive.expand(bad);throw new AssertionError("Accepted truncated compression");}catch(IOException expected){}
  System.out.println("ClockWerx release files, extracted-ZIP round trip and malformed-file rejection passed.");
 }
}
