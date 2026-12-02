# Windows only. Synthesizes each text in a list to its own 44.1 kHz mono wav with System.Speech.
# (The synthesizer's own word-boundary events were tried first and are not usable as ground truth: their
# AudioPosition drifts to about 2.7 times the real position.) Used by make-test-voice.mjs.
# Usage: tts-win.ps1 <spec.json> <outDir>      spec.json: { "rate": 0, "items": ["Picture", "a long day", ...] }
param([string]$Spec, [string]$OutDir)
Add-Type -AssemblyName System.Speech
$j = Get-Content -Raw -Path $Spec | ConvertFrom-Json
$s = New-Object System.Speech.Synthesis.SpeechSynthesizer
$s.Rate = [int]$j.rate
$fmt = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(44100, [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen, [System.Speech.AudioFormat.AudioChannel]::Mono)
$i = 0
foreach ($t in $j.items) {
  $s.SetOutputToWaveFile((Join-Path $OutDir ("w{0}.wav" -f $i)), $fmt)
  $s.Speak([string]$t)
  $i++
}
$s.Dispose()
