// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's: the
// SynthesisCallback an engine speaks an utterance into for TextToSpeech.synthesizeToFile, which writes a WAV file -- its
// header of 44 bytes made at done, when the length is known -- and says onStart as the engine starts, onDone once the file
// is whole. A word's mark is said as it comes (onRangeStart), there being nothing to play it by.
package android.speech.tts;

import android.util.Log;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;

class FileSynthesisCallback extends AbstractSynthesisCallback {
    private static final String TAG = "FileSynthesisRequest";
    private static final int MAX_AUDIO_BUFFER_SIZE = 8192;
    private static final int WAV_HEADER_LENGTH = 44;
    private static final short WAV_FORMAT_PCM = 0x0001;

    private final Object mStateLock = new Object();
    private final TextToSpeechService.UtteranceProgressDispatcher mDispatcher;
    private FileChannel mFileChannel;
    private int mSampleRateInHz, mAudioFormat, mChannelCount;
    private boolean mStarted, mDone;
    protected int mStatusCode = TextToSpeech.SUCCESS;

    FileSynthesisCallback(FileChannel fileChannel, TextToSpeechService.UtteranceProgressDispatcher dispatcher, boolean clientIsUsingV2) {
        super(clientIsUsingV2);
        mFileChannel = fileChannel;
        mDispatcher = dispatcher;
    }

    @Override
    void stop() {
        synchronized (mStateLock) {
            if (mDone || mStatusCode == TextToSpeech.STOPPED) return;
            mStatusCode = TextToSpeech.STOPPED;
            mFileChannel = null;
            mDispatcher.dispatchOnStop();
        }
    }

    @Override public int getMaxBufferSize() { return MAX_AUDIO_BUFFER_SIZE; }

    @Override
    public int start(int sampleRateInHz, int audioFormat, int channelCount) {
        if (audioFormat != android.media.AudioFormat.ENCODING_PCM_8BIT && audioFormat != android.media.AudioFormat.ENCODING_PCM_16BIT
                && audioFormat != android.media.AudioFormat.ENCODING_PCM_FLOAT)
            Log.e(TAG, "Audio format encoding " + audioFormat + " not supported. Please use one of AudioFormat.ENCODING_PCM_8BIT, "
                + "AudioFormat.ENCODING_PCM_16BIT or AudioFormat.ENCODING_PCM_FLOAT");
        mDispatcher.dispatchOnBeginSynthesis(sampleRateInHz, audioFormat, channelCount);
        synchronized (mStateLock) {
            if (mStatusCode == TextToSpeech.STOPPED) return errorCodeOnStop();
            if (mStatusCode != TextToSpeech.SUCCESS) return TextToSpeech.ERROR;
            if (mStarted) {
                Log.e(TAG, "Start called twice");
                return TextToSpeech.ERROR;
            }
            mStarted = true;
            mSampleRateInHz = sampleRateInHz;
            mAudioFormat = audioFormat;
            mChannelCount = channelCount;
            mDispatcher.dispatchOnStart();
            try {
                // (room for the header, written at done)
                mFileChannel.write(ByteBuffer.allocate(WAV_HEADER_LENGTH));
                return TextToSpeech.SUCCESS;
            } catch (IOException e) {
                Log.e(TAG, "Failed to write wav header to output file descriptor", e);
                mFileChannel = null;
                mStatusCode = TextToSpeech.ERROR_OUTPUT;
                return TextToSpeech.ERROR;
            }
        }
    }

    @Override
    public int audioAvailable(byte[] buffer, int offset, int length) {
        synchronized (mStateLock) {
            if (mStatusCode == TextToSpeech.STOPPED) return errorCodeOnStop();
            if (mStatusCode != TextToSpeech.SUCCESS) return TextToSpeech.ERROR;
            if (mFileChannel == null) {
                Log.e(TAG, "File not open");
                mStatusCode = TextToSpeech.ERROR_OUTPUT;
                return TextToSpeech.ERROR;
            }
            if (!mStarted) {
                Log.e(TAG, "Start method was not called");
                return TextToSpeech.ERROR;
            }
            byte[] bufferCopy = new byte[length];
            System.arraycopy(buffer, offset, bufferCopy, 0, length);
            mDispatcher.dispatchOnAudioAvailable(bufferCopy);
            try {
                mFileChannel.write(ByteBuffer.wrap(buffer, offset, length));
                return TextToSpeech.SUCCESS;
            } catch (IOException e) {
                Log.e(TAG, "Failed to write to output file descriptor", e);
                mFileChannel = null;
                mStatusCode = TextToSpeech.ERROR_OUTPUT;
                return TextToSpeech.ERROR;
            }
        }
    }

    @Override
    public int done() {
        synchronized (mStateLock) {
            if (mDone) {
                Log.w(TAG, "Duplicate call to done()");
                return TextToSpeech.ERROR;
            }
            if (mStatusCode == TextToSpeech.STOPPED) return errorCodeOnStop();
            if (mStatusCode != TextToSpeech.SUCCESS) {
                mDispatcher.dispatchOnError(mStatusCode);
                return TextToSpeech.ERROR;
            }
            if (mFileChannel == null) {
                Log.e(TAG, "File not open");
                return TextToSpeech.ERROR;
            }
            mDone = true;
            try {
                if (!mStarted) {
                    // (nothing was said: a file of no sound all the same, as an empty text makes)
                    mSampleRateInHz = 16000;
                    mAudioFormat = android.media.AudioFormat.ENCODING_PCM_16BIT;
                    mChannelCount = 1;
                    mFileChannel.write(ByteBuffer.allocate(WAV_HEADER_LENGTH));
                }
                mFileChannel.position(0);
                int dataLength = (int) (mFileChannel.size() - WAV_HEADER_LENGTH);
                mFileChannel.write(makeWavHeader(mSampleRateInHz, mAudioFormat, mChannelCount, dataLength));
                mFileChannel = null;
                mDispatcher.dispatchOnSuccess();
                return TextToSpeech.SUCCESS;
            } catch (IOException e) {
                Log.e(TAG, "Failed to write to output file descriptor", e);
                mFileChannel = null;
                return TextToSpeech.ERROR;
            }
        }
    }

    @Override public void error() { error(TextToSpeech.ERROR_SYNTHESIS); }

    @Override
    public void error(int errorCode) {
        synchronized (mStateLock) {
            if (mDone) return;
            mFileChannel = null;
            mStatusCode = errorCode;
        }
    }

    @Override public boolean hasStarted() { synchronized (mStateLock) { return mStarted; } }

    @Override public boolean hasFinished() { synchronized (mStateLock) { return mDone; } }

    private static ByteBuffer makeWavHeader(int sampleRateInHz, int audioFormat, int channelCount, int dataLength) {
        int sampleSizeInBytes = bytesPerSample(audioFormat);
        ByteBuffer header = ByteBuffer.wrap(new byte[WAV_HEADER_LENGTH]).order(ByteOrder.LITTLE_ENDIAN);
        header.put(new byte[] { 'R', 'I', 'F', 'F' });
        header.putInt(dataLength + WAV_HEADER_LENGTH - 8);
        header.put(new byte[] { 'W', 'A', 'V', 'E' });
        header.put(new byte[] { 'f', 'm', 't', ' ' });
        header.putInt(16);
        header.putShort(audioFormat == android.media.AudioFormat.ENCODING_PCM_FLOAT ? (short) 3 : WAV_FORMAT_PCM);
        header.putShort((short) channelCount);
        header.putInt(sampleRateInHz);
        header.putInt(sampleRateInHz * sampleSizeInBytes * channelCount);
        header.putShort((short) (sampleSizeInBytes * channelCount));
        header.putShort((short) (sampleSizeInBytes * 8));
        header.put(new byte[] { 'd', 'a', 't', 'a' });
        header.putInt(dataLength);
        header.flip();
        return header;
    }

    @Override
    public void rangeStart(int markerInFrames, int start, int end) { mDispatcher.dispatchOnRangeStart(start, end, markerInFrames); }
}
