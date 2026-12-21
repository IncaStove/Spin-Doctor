package org.spindoctor;
import java.util.*;
class CombinationChecks {
 public static void main(String[] args) {
  int combinations=0;
  Set<Integer> masks=new HashSet<>();
  for(int cycle:new int[]{0,9,10,19,20,47,100,1000}) {
   for(int seed=0;seed<35;seed++) {
    SpinGrid g=SpinGrid.generate(seed*7349L+11,2,cycle);
    int expected=cycle<10?1:cycle<20?2:3;
    if(Integer.bitCount(g.modifiers)!=expected)throw new AssertionError("Wrong count");
    for(int a=0;a<10;a++)for(int b=a+1;b<10;b++)
     if(g.hasTwist(a)&&g.hasTwist(b)&&!SpinGrid.compatible(a,b))throw new AssertionError("Conflict");
    int s=SpinGrid.initial();
    int[] route=g.solution(true);
    if(route==null)throw new AssertionError("No route");
    for(int a:route) {
     if(a>=4)s=g.reverseInput(s);
     s=g.advance(s,a%4,false);
     if(s<0)throw new AssertionError("Dead route");
    }
    if(!g.clears(s))throw new AssertionError("Not cleared");
    if(g.hasTwist(8) && g.reverseInput(SpinGrid.initial())!=SpinGrid.initial())throw new AssertionError("Reverse");
    masks.add(g.modifiers);combinations++;
   }
  }
  System.out.println(combinations+" boss boards replayed with 1/2/3 modifiers across early and endless cycles; "+masks.size()+" distinct combinations.");
 }
}
