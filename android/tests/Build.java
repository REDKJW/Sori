// Android Studio's desktop layoutlib omits android.os.Build. This test-only
// field selects the Intent reader for each OS level, outside the app sources.
package android.os;
public final class Build {
    public static final class VERSION {
        public static int SDK_INT=35;
    }
}
