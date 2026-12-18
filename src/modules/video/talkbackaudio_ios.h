#ifndef TALKBACKAUDIO_IOS_H
#define TALKBACKAUDIO_IOS_H

#include <QString>
#include <cstdint>
#include <functional>

struct TalkbackAudioIosPrivate;

class TalkbackAudioIosCapture
{
public:
    using PcmCallback = std::function<void(const int16_t *samples, int frameCount, int sampleRate, int channels)>;

    TalkbackAudioIosCapture();
    ~TalkbackAudioIosCapture();

    bool start(int preferredSampleRate, PcmCallback callback, QString *errorOut = nullptr);
    void stop();

private:
    TalkbackAudioIosPrivate *d = nullptr;
};

#endif // TALKBACKAUDIO_IOS_H
