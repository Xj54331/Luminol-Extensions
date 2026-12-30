/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef LUMISHARE_SENDER_H
#define LUMISHARE_SENDER_H
/* Separate the camera app from the desktop harness. Both the service
 * request and the eventual invitation must identify the same application.
 * The digest remains the hash of this plugin's own executable text. */
#define LS_CAMERA_APP "local.lumishare.s5"
#endif
