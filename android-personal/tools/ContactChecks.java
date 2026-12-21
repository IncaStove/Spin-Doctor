package org.spindoctor;
import java.util.*;

class ContactChecks {
    static void check(boolean good, String message) {
        if (!good) throw new AssertionError(message);
    }
    public static void main(String[] args) {
        for (int mask = 0; mask < 1024; mask++) if (SpinGrid.validModifiers(mask)) {
            SpinGrid grid = SpinGrid.fallback(42, 2, 0, mask);
            Arrays.fill(grid.peg, true);
            Arrays.fill(grid.hazard, -1);
            Arrays.fill(grid.sentinel, -1);
            Arrays.fill(grid.inverter, false);
            for (int[] edges : grid.edges) Arrays.fill(edges, 0);
            int start = SpinGrid.initial();
            int east = SpinGrid.neighbor(SpinGrid.START, 0);
            check(grid.canCatchAtContact(start), "Aligned peg must be catchable");
            for (int action : new int[] {SpinGrid.SWING, SpinGrid.FLIP}) {
                int caught = grid.catchAtContact(start, action, false);
                check(caught >= 0 && SpinGrid.cell(caught) == east, "Press must catch the currently aligned peg");
                check(SpinGrid.phase(caught) == SpinGrid.phase(start), "Immediate catch must not advance hazards");
                check(SpinGrid.angle(caught) == 2, "Hand must stay on the line between the pegs");
            }
            grid.hazard[east] = SpinGrid.phase(start);
            check(grid.catchAtContact(start, SpinGrid.SWING, false) < 0, "Catch must respect spikes");
            check(grid.catchAtContact(start, SpinGrid.SWING, true) >= 0, "Catch must respect protection");
            grid.edges[SpinGrid.START][0] = 1;
            check(!grid.canCatchAtContact(start), "Cannot catch through a wall");
            grid.edges[SpinGrid.START][0] = 0;
            grid.peg[east] = false;
            check(!grid.canCatchAtContact(start), "Cannot catch empty space");
        }
        System.out.println("Immediate aligned catches, hazard timing, protection and blocked catches passed for all compatible twists.");
    }
}
