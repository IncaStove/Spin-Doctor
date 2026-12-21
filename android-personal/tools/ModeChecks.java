package org.spindoctor;
import java.io.*;
import java.util.*;
public class ModeChecks {
    public static void main(String[] args) throws Exception {
        Random seeds = new Random(421);
        int max = 0, minHard = 999;
        for (int tier = 0; tier < 4; tier++) {
            int min=999, maxTime=0, total=0, fallbacks=0;
            for (int i=0; i<100; i++) {
                long seed=seeds.nextLong();
                SpinGrid a=SpinGrid.generate(seed,tier,i);
                SpinGrid b=SpinGrid.generate(seed,tier,i);
                check(Arrays.equals(a.peg,b.peg) && Arrays.equals(a.hazard,b.hazard)
                    && Arrays.equals(a.key,b.key), "seed replay");
                int len = play(a);
                int pegs=0;
                for(boolean p:a.peg) if(p) pegs++;
                int features=0;
                for(int cell=0;cell<SpinGrid.CELLS;cell++)
                    for(int direction=0;direction<4;direction++) features+=a.edges[cell][direction];
                if(features==0 && pegs==SpinGrid.WIDTH) fallbacks++;
                for(int cell=0;cell<SpinGrid.CELLS;cell++)
                    for(int direction=0;direction<4;direction++) {
                        int neighbor=SpinGrid.neighbor(cell,direction);
                        if(neighbor>=0) check(a.edges[cell][direction]==a.edges[neighbor][(direction+2)%4],"edge asymmetry");
                    }
                check(Arrays.deepEquals(a.edges,b.edges) && Arrays.equals(a.sentinel,b.sentinel),"feature determinism");
                min=Math.min(min,len); maxTime=Math.max(maxTime,len); total+=len;
            }
            System.out.println("Tier "+tier+" with 100 seeds: "+min+"–"+maxTime+" moves, average "+total/100
                +", fallbacks "+fallbacks);
        }
        for(int stage=0;stage<SpinGrid.CHALLENGES.length;stage++) {
            SpinGrid hard=new ChallengeRun(ChallengeRun.HARD,0,stage).grid();
            int n=play(hard);
            minHard=Math.min(minHard,n);
            max=Math.max(max,n);
            System.out.print(n+" ");
        }
        System.out.println("\nAll "+SpinGrid.CHALLENGES.length+" fixed challenges cleared by replay.");
        for (int stage=0;stage<12;stage++) {
            ChallengeRun emb=new ChallengeRun(ChallengeRun.EMB,108,stage);
            check(emb.tier()==stage%3,"wrong progression");
            emb.wallet=800;
            long earned=emb.clear(36,9,-1);
            int[] offers=emb.offers();
            check(offers[0]!=offers[1] && offers[0]!=offers[2] && offers[1]!=offers[2],"duplicate offer");
            check(emb.buy(offers[0]) && !emb.buy(offers[1]) && emb.score==earned
                && emb.wallet==800+earned-ChallengeRun.COST[offers[0]],"shop");
            ByteArrayOutputStream bytes=new ByteArrayOutputStream();
            emb.write(new DataOutputStream(bytes));
            ChallengeRun restored=ChallengeRun.read(new DataInputStream(new ByteArrayInputStream(bytes.toByteArray())),ChallengeRun.EMB);
            check(Arrays.equals(offers,restored.offers()) && restored.item==offers[0] && restored.stage==stage,"saved shop");
            restored.next();
            check(restored.stage==stage+1 && restored.state==ChallengeRun.PLAYING && restored.item==offers[0],"power carried");
        }
        SpinGrid collision=SpinGrid.generate(3,3,1);
        Arrays.fill(collision.peg,true);
        for(int[] edge:collision.edges) Arrays.fill(edge,0);
        Arrays.fill(collision.hazard,-1); Arrays.fill(collision.sentinel,-1);
        int initial=SpinGrid.initial(), south=SpinGrid.neighbor(SpinGrid.START,1);
        collision.edges[SpinGrid.START][1]=1;
        int bounced=collision.advance(initial,SpinGrid.SWING,false);
        check(SpinGrid.cell(bounced)==SpinGrid.START && SpinGrid.direction(bounced)==-1,"wall bounce");
        collision.edges[SpinGrid.START][1]=0;
        collision.hazard[south]=1;
        check(collision.advance(initial,SpinGrid.SWING,false)<0,"spike collision");
        check(collision.advance(initial,SpinGrid.SWING,true)>=0,"protection");
        collision.hazard[south]=-1;
        int east=SpinGrid.neighbor(SpinGrid.START,0);
        collision.sentinel[east]=1;
        check(collision.advance(initial,SpinGrid.WAIT,false)<0,"sentry hits stationary pivot");
        check(collision.advance(initial,SpinGrid.WAIT,true)>=0,"sentry protection");
        collision.edges[east][2]=1;
        check(collision.advance(initial,SpinGrid.WAIT,false)>=0,"wall blocks sentry");
        ChallengeRun base=new ChallengeRun(ChallengeRun.EMB,0,0);
        ChallengeRun multi=new ChallengeRun(ChallengeRun.EMB,0,0);
        long gain=base.clear(40,8,-1);
        check(multi.clear(40,8,ChallengeRun.MULTIPLIER)==gain*2,"multiplier");
        ChallengeRun interest=new ChallengeRun(ChallengeRun.EMB,0,0);
        interest.wallet=400;
        check(interest.clear(40,8,ChallengeRun.INTEREST)==gain+200,"interest");
        AudioBuffer a=new AudioBuffer(8);
        a.append(new short[]{1,2,3,4,5,6},6);
        List<Short> sound=new ArrayList<>();
        a.drain((buffer, start, length)->{sound.add(buffer[start]); sound.add(buffer[start+1]);return 2;});
        a.append(new short[]{7,8,9,10},4);
        a.drain((buffer,start,length)->{
            for(int i=0;i<length;i++)sound.add(buffer[start+i]);
            return length;
        });
        check(sound.equals(Arrays.asList((short)1,(short)2,(short)3,(short)4,(short)5,(short)6,
          (short)7,(short)8,(short)9,(short)10)),"partial audio recovery");
        SuspendSession session=new SuspendSession();
        session.observe(false,true,true,300); session.observe(false,false,true,400);
        check(!session.checkpointDue(3399) && session.checkpointDue(3400),"autosave interval");
        session.checkpointAttempted(3400,false);
        check(session.checkpointDue(6400),"retry");
        System.out.println("EMB progression, persistence, shop, audio queue and checkpoint checks passed.");
    }
    static int play(SpinGrid grid) {
        int[] actions=grid.solution(true);
        check(actions!=null,"no forgiving solution");
        int state=SpinGrid.initial();
        for(int action:actions) {
            if(action>=4)state=grid.reverseInput(state);
            state=grid.advance(state,action%4,false);
            check(state>=0,"solver would die");
        }
        check(grid.clears(state),"solver did not clear");
        return actions.length;
    }
    static void check(boolean good,String what) { if(!good)throw new AssertionError(what); }
}
