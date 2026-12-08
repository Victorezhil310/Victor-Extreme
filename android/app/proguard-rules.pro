-keep class com.victorextreme.racer.MainActivity { *; }
-keepclassmembers class com.victorextreme.racer.MainActivity {
    public void vibrateDevice(int);
    public void finishGame();
}
