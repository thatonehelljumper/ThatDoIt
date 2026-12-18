package org.qtproject.example.ThatDoIt;

import android.app.Activity;
import android.app.DatePickerDialog;

public final class DatePicker {
    private static long owner = 0;
    private static DatePickerDialog dialog = null;

    private DatePicker() {}

    public static void show(
            final Activity activity, final int year, final int month, final int day,
            final long nativeOwner) {
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                dismiss(0);
                owner = nativeOwner;
                dialog = new DatePickerDialog(activity,
                    new DatePickerDialog.OnDateSetListener() {
                        @Override
                        public void onDateSet(
                                android.widget.DatePicker view, int selectedYear,
                                int selectedMonth, int selectedDay) {
                            final long callbackOwner = owner;
                            owner = 0;
                            dialog = null;
                            if (callbackOwner != 0)
                                onDateSelected(callbackOwner, selectedYear, selectedMonth + 1, selectedDay);
                        }
                    }, year, month, day);
                final long dialogOwner = nativeOwner;
                dialog.setOnDismissListener(new android.content.DialogInterface.OnDismissListener() {
                    @Override
                    public void onDismiss(android.content.DialogInterface dismissedDialog) {
                        if (owner == dialogOwner)
                            owner = 0;
                        dialog = null;
                    }
                });
                dialog.show();
            }
        });
    }

    public static void dismiss(long nativeOwner) {
        if (nativeOwner != 0 && owner != nativeOwner)
            return;
        owner = 0;
        if (dialog != null) {
            dialog.setOnDismissListener(null);
            dialog.dismiss();
            dialog = null;
        }
    }

    private static native void onDateSelected(long owner, int year, int month, int day);
}
