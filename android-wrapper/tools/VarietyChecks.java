package org.spindoctor;
import java.util.*;
import java.io.*;
class VarietyChecks {
 public static void main(String[] args)throws Exception {
  Set<Integer> layouts=new HashSet<>(), bosses=new HashSet<>();
  int min=60,max=0;
  for(int seed=0;seed<120;seed++) {
   SpinGrid board=SpinGrid.generate(seed,seed%2,seed/3);
   layouts.add(board.layout);
   int count=0;for(boolean peg:board.peg)if(peg)count++;
   min=Math.min(min,count);max=Math.max(max,count);
   SpinGrid boss=SpinGrid.generate(seed,2,seed%7);
   bosses.add(boss.theme);
   for(boolean peg:boss.peg)if(!peg)throw new AssertionError("Boss must be full grid");
   if(boss.solution(true)==null)throw new AssertionError("Unsolvable boss");
   if(boss.hasTwist(2)) {
    boolean found=false;for(boolean inverter:boss.inverter)found|=inverter;
    if(!found)throw new AssertionError("Missing polarity pads");
   }
   if(boss.hasTwist(4) && boss.firstKey!=2)throw new AssertionError("Key order");
  }
  if(layouts.size()!=6 || bosses.size()!=10 || min==max)throw new AssertionError("Insufficient variety");
  System.out.println("6 layouts and 10 boss twists covered. Easy/medium occupancy "+min+"–"+max+" of 60 pegs.");
 }
}
