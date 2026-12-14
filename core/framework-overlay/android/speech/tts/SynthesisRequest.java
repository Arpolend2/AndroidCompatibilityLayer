// Overlay of core/framework/gen-src/android/speech/tts/SynthesisRequest.java (tools/build-framework.sh). It differs in being
// Android's: the generated stub kept nothing, and an engine was asked to speak no text in no language at no rate.
package android.speech.tts;

import android.os.Bundle;

public final class SynthesisRequest {
    private final CharSequence mText;
    private final Bundle mParams;
    private String mVoiceName, mLanguage, mCountry, mVariant;
    private int mSpeechRate, mPitch, mCallerUid;

    public SynthesisRequest(String text, Bundle params) {
        mText = text;
        mParams = new Bundle(params);
    }

    public SynthesisRequest(CharSequence text, Bundle params) {
        mText = text;
        mParams = new Bundle(params);
    }

    @Deprecated public String getText() { return mText.toString(); }
    public CharSequence getCharSequenceText() { return mText; }
    public String getVoiceName() { return mVoiceName; }
    public String getLanguage() { return mLanguage; }
    public String getCountry() { return mCountry; }
    public String getVariant() { return mVariant; }
    public int getSpeechRate() { return mSpeechRate; }
    public int getPitch() { return mPitch; }
    public Bundle getParams() { return mParams; }
    public int getCallerUid() { return mCallerUid; }

    void setLanguage(String language, String country, String variant) {
        mLanguage = language;
        mCountry = country;
        mVariant = variant;
    }
    void setVoiceName(String voiceName) { mVoiceName = voiceName; }
    void setSpeechRate(int speechRate) { mSpeechRate = speechRate; }
    void setPitch(int pitch) { mPitch = pitch; }
    void setCallerUid(int uid) { mCallerUid = uid; }
}
