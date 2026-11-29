### Testing Trial Log — 22/11/2026

Calibration test file has been attached to this file (data collection).
During the previous runs when playing an audio of glass breaking or baby crying it mostly returned smoke alarm. On careful analysis it turns out the frequency domain of each sound is overlapping causing most of the audio played through mobile stuck in the frequency domain of smoke alarm. While a normal baby crying rarely results in baby crying itself.

- Considering the facts I am going to be using mobile as a speaker and play various sounds for prototype during finals or completion of the prototype I will include the data of baby crying and real life sound of glass break.
- Previous run failed, indicating the need for actual data to determine the correct range and domain for each particular sound and notify it correspondingly.
- Since this is a trial run, test audio was played through a mobile phone at max volume **50 cm** away from the mic to collect baseline data and write the corresponding code.

**Collected Telemetry Data (Avg / Peak):**

- `FAN_BASELINE` (`586 frames`): Knock `569729 / 1219083` | Cry `383149 / 802355` | Bell `305022 / 802355` | Smoke `169805 / 470174` | Glass `15375 / 37854` | Sharpness `3.7 / 7.0`
- `BABY_CRY` (`680 frames`): Knock `1239904 / 13686044` | Cry `2953376 / 22703087` | Bell `4161312 / 36821049` | Smoke `4333353 / 36821049` | Glass `910312 / 11428431` | Sharpness `4.5 / 11.3`
- `SMOKE_ALARM` (`660 frames`): Knock `1495062 / 6414840` | Cry `3162271 / 14938818` | Bell `4040831 / 14938818` | Smoke `5844579 / 39331829` | Glass `799040 / 3983924` | Sharpness `5.2 / 10.9`
- `GLASS_BREAK` (`769 frames`): Knock `592466 / 5556941` | Cry `894878 / 6809521` | Bell `1116410 / 6969211` | Smoke `2026087 / 16498532` | Glass `1419372 / 13931195` | Sharpness `3.6 / 19.8`
- `DOOR_KNOCK` (`775 frames`): Knock `861768 / 7573049` | Cry `1041537 / 11357408` | Bell `959328 / 11357408` | Smoke `1005307 / 21844156` | Glass `323418 / 9994493` | Sharpness `3.6 / 8.1`

**Outcome & Bottleneck:**

- Test data has been collected and used to write the calibrated thresholds in the pod code.
- **Bottleneck:** Right now, the test data is played using a mobile phone close to the mic (`50 cm`) instead of across various distances, meaning the code and pod can currently only recognize audio similar to what it was tested with.

- Next step is collect data with various conditions like fan_baseline included with the various sounds and also with various distances.
- Note the data varies from room to room.

- The new code works the website looks cool and recognition is nearly 70 to 80 %
  OUT OF 10 TRIES NEARLY 7 READING ARE CORRECT, (note this testing has been done only on the same room approx same distance between mic and speaker.) 
  But it is still not accurate enough.

  OUTPUT :
  
| Detection Log | Status |

| `DOOR KNOCKING! (2 knocks) Knock: 3861723` | 🟢 Correct |
| `GLASS BREAK! Glass: 1777143 \| Cry: 1363705 \| Knock: 726193` | 🟢 Correct |
| `BABY CRY! Cry: 242822 \| Smoke: 75554 \| Glass: 13130` | 🔴 Incorrect |
| `DOOR KNOCKING! (2 knocks) Knock: 42135529` | 🟢 Correct |
| `DOOR KNOCKING! (3 knocks) Knock: 6909607` | 🟢 Correct |
| `GLASS BREAK! Glass: 886747 \| Cry: 540771 \| Knock: 371655` | 🟢 Correct |
| `SMOKE ALARM! Smoke: 4617576 \| Cry: 402779 \| Sharp: 3.1` | 🟢 Correct |
| `GLASS BREAK! Glass: 1102140 \| Cry: 355192 \| Knock: 351217` | 🔴 Incorrect |
| `BABY CRY! Cry: 5672443 \| Smoke: 5672443 \| Glass: 2234740` | 🟢 Correct |
| `BABY CRY! Cry: 1869018 \| Smoke: 2866699 \| Glass: 674966` | 🔴 Incorrect |
