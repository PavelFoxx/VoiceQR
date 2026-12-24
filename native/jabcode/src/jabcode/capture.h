#pragma once
// Camera state is only accessed inside the serialized VoiceQR decoder.
void jabStartFrame(long long stream, long long millis);
void jabFinishFrame(int success);
int jabInFrame(void);
int jabAccumulated(void);
