// SPDX-License-Identifier: GPL-3.0-or-later
package quavel.noten;

import android.graphics.Bitmap;
import android.os.ParcelFileDescriptor;

interface IPageRenderer {
    /** Seitenzahl der PDF-Datei, 0 wenn sie sich nicht lesen lässt. */
    int pageCount(in ParcelFileDescriptor file);
    /** Eine Seite in der gewünschten Breite, null wenn sie sich nicht darstellen lässt. */
    Bitmap render(in ParcelFileDescriptor file, boolean pdf, int page, int width);
}
