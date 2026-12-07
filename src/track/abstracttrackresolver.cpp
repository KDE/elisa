/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "abstracttrackresolver.h"

AbstractTrackResolver::AbstractTrackResolver(QObject *parent)
    : QObject(parent)
{
}

#include "moc_abstracttrackresolver.cpp"
