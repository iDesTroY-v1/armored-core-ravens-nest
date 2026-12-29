package trilogy.ac;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Process;

/** Runs in a process of its own: ends the game's process and opens the app anew. */
public class RestartActivity extends Activity {
    static final String OLD = "old";

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        int old = getIntent().getIntExtra(OLD, 0);
        if (old > 0) Process.killProcess(old);
        Intent i = new Intent(this, StartActivity.class);
        i.putExtra(StartActivity.CHOOSE, getIntent().getBooleanExtra(StartActivity.CHOOSE, false));
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        startActivity(i);
        finish();
        Runtime.getRuntime().exit(0);
    }
}
