package org.spindoctor;
import java.util.*;

class PolishChecks {
    static void check(boolean good, String why) {
        if (!good) throw new AssertionError(why);
    }

    static void replay(SpinGrid grid) {
        int[] route = grid.solution(true);
        check(route != null, "Fallback has no safe route");
        int state = SpinGrid.initial();
        for (int action : route) {
            if (action >= 4) state = grid.reverseInput(state);
            state = grid.advance(state, action % 4, false);
            check(state >= 0, "Fallback route dies");
        }
        check(grid.clears(state), "Fallback route does not clear");
    }

    public static void main(String[] args) {
        for (int tier = 0; tier < 4; tier++) {
            for (long seed : new long[] {0, 1, -1, 42, Long.MIN_VALUE, Long.MAX_VALUE}) {
                SpinGrid grid = SpinGrid.fallback(seed, tier, 1000, -1);
                replay(grid);
                if (tier == 0) check(!grid.rule().contains("keys"), "Easy briefing asks for absent keys");
                else check(grid.requiredKeys == 3, "Fallback dropped keys");
            }
        }
        for (int mask = 0; mask < 1024; mask++) if (SpinGrid.validModifiers(mask)) {
            SpinGrid grid = SpinGrid.fallback(917, 2, 0, mask);
            check(grid.modifiers == mask, "Fallback dropped selected twists");
            replay(grid);
        }
        SpinGrid grid = SpinGrid.fallback(42, 0, 0, -1);
        int hazard = SpinGrid.START + 1;
        int bonus = SpinGrid.START + 2;
        Arrays.fill(grid.hazard, -1);
        grid.peg[hazard] = grid.bonus[hazard] = true;
        grid.peg[bonus] = grid.bonus[bonus] = true;
        grid.hazard[hazard] = 1;
        final List<Integer> colors = new ArrayList<>();
        final List<Integer> bonusColors = new ArrayList<>();
        BoardArt.paint(new BoardArt.Surface() {
            public void line(float x,float y,float ex,float ey,float width,int color) {}
            public void ring(float x,float y,float radius,float width,int color) {}
            public void disc(float x,float y,float radius,int color) {
                if (Math.abs(x - hazard % SpinGrid.WIDTH * 100f) < 1
                    && Math.abs(y - hazard / SpinGrid.WIDTH * 100f) < 1) colors.add(color);
                if (Math.abs(x - bonus % SpinGrid.WIDTH * 100f) < 1
                    && Math.abs(y - bonus / SpinGrid.WIDTH * 100f) < 1) bonusColors.add(color);
            }
        }, grid, SpinGrid.initial(), 0, 100, 0, 0, 0, 0);
        check(colors.contains(0xffee4935), "Bonus obscures active hazard colour");
        check(!colors.contains(0xff4c9ddd), "Hazard is rendered as a blue bonus peg");
        check(bonusColors.contains(0xff9aacb8), "Bonus must keep its silver peg");
        check(!bonusColors.contains(0xff4c9ddd), "Bonus must not use a solid blue peg");
        for (int tier = 0; tier < 4; tier++) for (int seed = 0; seed < 25; seed++) {
            SpinGrid generated = SpinGrid.generate(seed, tier, seed);
            for (int i = 0; i < SpinGrid.CELLS; i++)
                check(!generated.bonus[i] || (generated.hazard[i] < 0 && generated.sentinel[i] < 0),
                    "Bonus and hazard overlap");
        }
        grid.hazard[hazard] = 2;
        // The first move goes south. Use that peg to check arrival-only spikes.
        int south = SpinGrid.neighbor(SpinGrid.START, 1);
        grid.peg[south] = true;
        grid.hazard[south] = 2;
        int safeLanding = grid.advance(SpinGrid.initial(), SpinGrid.SWING, false);
        check(safeLanding >= 0, "Unlit spike should allow landing");
        check(grid.advance(safeLanding, SpinGrid.WAIT, false) >= 0, "Spikes must match the arrival-only instructions");
        System.out.println("Forced fallback routes, custom combinations, hazard visibility and spike instructions passed.");
    }
}
