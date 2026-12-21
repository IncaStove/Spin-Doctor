package org.spindoctor;
import java.io.*;
class MasteryChecks {
 static void check(boolean good,String text){if(!good)throw new AssertionError(text);}
 static ChallengeRun roundtrip(ChallengeRun run)throws Exception{
  ByteArrayOutputStream bytes=new ByteArrayOutputStream();run.write(new DataOutputStream(bytes));
  return ChallengeRun.read(new DataInputStream(new ByteArrayInputStream(bytes.toByteArray())),run.mode);
 }
 public static void main(String[] args)throws Exception{
  int[] unlocks={0,3,6,9,12,15,18,20,21};
  for(int i=0;i<unlocks.length;i++)check(RunProgress.unlockedHardLevels(unlocks[i])==i,"Unlock boundary");
  ChallengeRun emb=new ChallengeRun(0,42,62);
  check(RunProgress.completedBosses(emb)==20,"Must clear boss 21");
  emb.clear(40,5,-1);
  check(RunProgress.completedBosses(emb)==21,"Master clear");
  long wallet=emb.wallet,score=emb.score;
  emb.next();check(RunProgress.completedBosses(emb)==21,"Endless continues");
  ChallengeRun custom=new ChallengeRun(3,emb.seed,emb.stage);
  custom.masterTwists=(1<<1)|(1<<3)|(1<<9);
  custom.masterDifficulty=2;
  custom.score=345;
  ChallengeRun restored=roundtrip(custom);
  check(restored.stage==63 && restored.masterTwists==custom.masterTwists && restored.masterDifficulty==2,"Custom export");
  ChallengeRun retry=restored.retrySeed();
  check(retry.mode==restored.mode && retry.seed==restored.seed && retry.stage==0
    && retry.masterTwists==restored.masterTwists && retry.masterDifficulty==restored.masterDifficulty,
    "Retry must preserve imported custom rules");
  check(retry.score==0 && retry.wallet==0 && retry.item==-1 && retry.state==ChallengeRun.PLAYING,
    "Retry must start a fresh run");
  SpinGrid grid=restored.grid();
  check(grid.modifiers==custom.masterTwists && grid.solution(true)!=null,"Custom solver");
  custom.clear(50,5,-1);
  check(emb.wallet==wallet && emb.score==score && custom.wallet==0,"Economy isolation");
  check(RunProgress.completedBosses(custom)==0,"Custom cannot earn ranked mastery");
  // A previous-version save must remain readable.
  ByteArrayOutputStream bytes=new ByteArrayOutputStream();DataOutputStream out=new DataOutputStream(bytes);
  out.writeInt(1);out.writeInt(0);out.writeLong(9);out.writeInt(62);out.writeInt(1);out.writeInt(-1);
  out.writeLong(20000);out.writeLong(1350);
  ChallengeRun legacy=ChallengeRun.read(new DataInputStream(new ByteArrayInputStream(bytes.toByteArray())),0);
  check(legacy.wallet==1350 && RunProgress.completedBosses(legacy)==21,"Legacy migration");
  try {ChallengeRun.read(new DataInputStream(new ByteArrayInputStream(bytes.toByteArray())),1);throw new AssertionError("Wrong-mode accepted");}
  catch(IOException expected){}
  for(int mask=0;mask<1024;mask++)if(SpinGrid.validModifiers(mask)){
   SpinGrid g=SpinGrid.generate(917L,2,0,mask);
   check(g.modifiers==mask,"Custom modifiers dropped");
   int[] path=g.solution(true);check(path!=null,"Unsolvable custom combination");
   int state=SpinGrid.initial();
   for(int action:path){if(action>=4)state=g.reverseInput(state);state=g.advance(state,action%4,false);check(state>=0,"Custom route dies");}
   check(g.clears(state),"Custom route incomplete");
  }
  System.out.println("Mastery thresholds, legacy migration, custom saves, mode isolation and all compatible custom combinations passed.");
 }
}
