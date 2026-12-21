package org.spindoctor;
import java.io.*;
import java.util.zip.*;
public class ImportChecks {
 public static void main(String[] args) throws Exception {
  ByteArrayOutputStream zip=new ByteArrayOutputStream(), game=new ByteArrayOutputStream();
  try(ZipOutputStream out=new ZipOutputStream(zip)){
   for(String n:"USD.EXE LEVELS.CLL CWXGRAFX.BIN CWXTITLE.BIN WING.DLL WINGDE.DLL WINGDIB.DRV WINGPAL.WND".split(" ")){
    out.putNextEntry(new ZipEntry("folder/"+n));out.write(1);out.closeEntry();
   }
  }
  GameArchive.prepareUltimate(new ByteArrayInputStream(zip.toByteArray()),game);
  if(!EditionChecks.entries(game.toByteArray()).keySet().containsAll(java.util.Arrays.asList("SPINDOC/USD.EXE","WINDOWS/SYSTEM/WING.DLL","DOSBOX.BAT"))) throw new AssertionError();
  try{GameArchive.prepareUltimate(new ByteArrayInputStream(new byte[0]),game);throw new AssertionError();}catch(IOException ok){}
  System.out.println("Ultimate synthetic import and rejection passed");
  if(args.length>0){
   ByteArrayOutputStream cw=new ByteArrayOutputStream();
   try(InputStream in=new FileInputStream(args[0])){EditionArchive.prepare(in,new File(args[1]),cw);}
   File tmp=File.createTempFile("cw-test",".zip",new File(args[1]));
   try{java.nio.file.Files.write(tmp.toPath(),cw.toByteArray()); EditionChecks.main(new String[]{tmp.getPath(),args[1]});}
   finally{tmp.delete();}
  }
 }
}
