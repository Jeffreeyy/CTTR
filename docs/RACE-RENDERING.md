# Race rendering and results

These changes apply to the Windows player with the US disc. The [multiplayer guide](MULTIPLAYER.md) covers the player controls and the [performance guide](PERFORMANCE.md) describes the replay tools. Use the same build throughout a room.

## Flyover and visibility

**Start Now.** The game draws its normal accelerator shortcut during the flyover. Network matches start consuming synchronized driving input at the grid. Accepting that shortcut locally could advance one machine early. The network setup now suppresses just the Start Now label, including its button glyph. The flyover plays out for everyone. Offline players keep their shortcut.

**Curved borders.** The original black shapes run past the edges of a 640-pixel canvas. The widescreen HUD layout pulled them back into the safe area, leaving gaps at the sides. In the network view one shape could also share a draw with the split-screen divider. The renderer recognizes the edge meshes by size, depth, texture and coverage, leaves them on the full canvas and collapses only the divider. Ordinary HUD elements keep their current scale.

**Distant objects.** The game started fading props and rejecting scenery before the graphics backend ever saw them. The player raises those two software distances to 1,600 game units during driving, including the opening camera. The replay used original values of 600 and 700. The hooks check the original instructions, preserve longer ranges and leave saved settings and projection depth alone. Geometry storage grows on demand up to 64 MiB and 262,144 commands per picture, four times the previous ceilings. A mid-picture flush can invalidate interpolation history. The tests did not establish that the old ceiling caused the recorded flicker.

The distance change gives the renderer more geometry. Fog, scripted spawns, authored level boundaries, clipping and camera visibility still apply. The test covers the main race paths and cannot establish that every track asset stays visible from every position.

**Rearview mirror.** Online and LAN use a local full-window view of one of the game's two split-screen cameras. Those cameras omit the mirror pass. That behavior remains in place. The normal single-player rearview is preserved.

## Boost, vehicle motion and shadows

**Boost.** The game copied the previous picture at 320 × 224, or two 320 × 112 views in split screen, then enlarged and blended it over the road. It also left a second outline on nearby moving models. The graphics backend now skips the matching copy and overlay in both layouts. The signatures check the source, destination, drawing primitive and clip rectangle. The glow, shadow and rearview passes remain available. Acceleration and game timing are unchanged.

**Turret and wheels.** The old offline path could match a combined vehicle to the previous solo cars' colliders. It also lacked several checks used for the network cameras. All race views now consult the live roster, use the suspension for complete wheel strips, allow the wider combined vehicle bounds and follow independently moving attachments. A lighting or alpha change during firing no longer invalidates a verified geometric match. Repeated vertices use a shared path. Unverified matches do not authorize a new attachment.

**Tire marks.** A new short ribbon starts inside the car's bounds. A vehicle match could pull the first section along with the car, then snap it back to the track. The renderer tracks validated texture writes and recognizes black strips using the 16 × 16 tire material. It keeps them in the road projection and excludes them from both vehicle and attachment matching.

**Airborne shadows.** The contact volume extended ten units along the light. That could put a long strip of shadow across a lower deck or bank. The player limits the identified ten-unit race mesh to 1.5 units before clipping. This preserves the closed volume and allows the contact shadow to disappear over a gap. On intermediate pictures the mask follows the same vehicle when the packet layout and winding agree. A topology change retains the native mask.

## Motion at high refresh rates

The frame counter measures throughput. At 144 Hz a game update spans about 4.8 display intervals. Splitting every update into equal fourths or fifths advanced motion by about 8.34 or 6.67 ms even when consecutive display slots were 6.94 ms apart. This can produce a visible speed change at a steady frame count.

The player now carries the fraction of a refresh left over from the previous update into every sample, including the last one. On a fully budgeted 144 Hz series the next pose advances by 6.94 ms across update boundaries. The original simulation, audio and network clocks still drive the game. A slow GPU, audio recovery or a delayed network input can still cause uneven delivery. Reduced series deliberately cover the whole game update.

## Results and disconnects

The previous results packet normally contained connected humans only. A two-person room could shrink to one row, leaving no indication of the rest of the field. The recorded finish showed this one-person result on the same board used for the lobby.

The host now reads all eight Race slots, freezes completed places and remembers the latest valid order through respawns. It still waits only for connected people. After the last person finishes, the existing 60-update finish animation runs. Drivers still racing are scored by position at that point. The eight four-bit places fit the existing result message. Guests acknowledge the same order. No CPU acknowledgement is required.

The board lists each racer, keeps shared places for teammates, labels computer entrants with **CPU** and marks takeovers with **AI -** and the guest nickname. The board remains open until **Return to lobby** or Back. Aborting a match still skips scoring. A compact result remains readable for older hosts or if a participant never provides usable statistics after the additional grace period. Cup payouts and arena scoring are unchanged.

## Verification

The tests used Windows x64, D3D12, the US disc and disposable profiles. Captures and checkpoints stay local.

| Check | Evidence |
| --- | --- |
| Player | All 31 CTest cases passed in private and portable builds. Cases cover the prompt, border meshes, blur signatures and exclusions, distance gates, merged vehicles, tire material, shared places and a lone host winning. |
| Online protocol | All 12 local relay tests passed, including native Windows clients, guest departures and a host finishing alone. |
| Two players | A loopback Deep Sea Driving finish with a wide guest produced 281 matching race checks. Both clients acknowledged all eight places and the room started another match. |
| Guest departure | A guest disconnected during loading in a two-seat loopback race. The replacement finished second. The host finished eighth and received all eight places after 11,872 samples. No departed guest acknowledgement was needed. |
| Scenery and boost | The same Tiki Turbo checkpoint produced 651 game pictures and 645 intermediate pictures per build. The number of transformed vertices rose from 42.8 to 49.7 million. These totals measure renderer work and can include repeated objects. Matched frames showed sharper road detail during boost. |
| Shadows and attachments | Captured takeoff and landing on the wooden bridge with enhanced rendering. Compared 220 consecutive gunner fields and 250 steering fields per build. The visual and motion checks sample particular views. Foreground occlusion and muzzle flashes remain visible. |
| Refresh scheduling | At each of 120, 144 and 150 Hz the test spans 30,000 updates over 1,001 seconds. Under the full budget every sample stays within 0.01 microseconds of its intended motion time, including the fourth-to-fifth-slot transition. |

The test desktop reported 60 Hz. In one matched Enhanced replay the previous and current builds averaged 59.99 and 59.89 presentations per second, respectively. Neither had an audio underrun. A separate diagnostic build used a 144 Hz scheduler with the swap-chain wait disabled to bypass the 60 Hz desktop. It issued 143.68 presentations per second with zero audio underruns. Submission intervals still varied, with a 14.77 ms 95th percentile. The scheduler test checks the spacing of motion samples. Physical 144 Hz scanout and an internet race between separate PCs remain unverified.

To repeat these checks, run the [Windows tests](BUILDING.md), the [two-client and guest drop runs](MULTIPLAYER.md#verify-an-eight-player-race-on-one-machine) and the [Tiki Turbo replay](PERFORMANCE.md). Compare consecutive fields separately from frame timing. Exporting pictures changes the renderer's scheduling. Use a visible window on a physical high-refresh display for scanout measurements.
