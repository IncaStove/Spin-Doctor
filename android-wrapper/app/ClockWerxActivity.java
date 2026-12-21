// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

import java.io.File;

/** Runs in an isolated Android process because the emulator is a native singleton. */
public final class ClockWerxActivity extends MainActivity {
    @Override protected boolean clockEdition() { return true; }

    @Override public File getFilesDir() {
        File directory = new File(super.getFilesDir(),"clockwerx");
        if (!directory.isDirectory()) directory.mkdirs();
        return directory;
    }
}
