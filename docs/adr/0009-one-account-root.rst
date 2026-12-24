.. SPDX-License-Identifier: GPL-2.0-only
.. SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>

====================================================================
ADR 0009: Use one account, admin, for the console, ssh and the panel
====================================================================

:Status: Accepted
:Date: 2026-10-19
:Deciders: the maintainer

Summary
=======

The stick has one user, admin, and one password, which the serial console,
ssh and the web panel all ask for; a change in any of them changes it in
all three. At the first start the password is taken from the shipped
firmware's administrator account, so the owner signs in with the password
they already know. Otherwise there is no password: the panel asks for one
before anything else, and ssh takes keys only until it is set.

Context
=======

A stick can be reached in three ways: the serial console inside its case,
ssh and the web panel. A unit in its owner's hands needs a way in that does
not depend on anyone else's key, and a console that does not hand a shell to
whoever opens the case. The stick is managed by one person, its owner, so
there are no users to separate.

The shipped firmware has an administrator account of its own, whose
password its owner may have changed on its web page; its files on the
``config`` partition keep that password. Its factory default is ``admin``,
which is printed in this repository as well.

Decision
========

The stick has one account a person signs in with, ``admin``, with one
password. It is the superuser, user ID 0, under that name. ``root`` stays in
``/etc/passwd`` as the system's own name of user ID 0, with no password and
``/bin/false`` for a shell, so that no one signs in with it, by password or
by key.

* The configuration store keeps the password's hash in the form of
  ``crypt()``: SHA-256 (``$5$``), 20,000 rounds and a salt of 16 random
  characters, which costs about half a second to check on the stick.
  ``onu-config password`` hashes a new password with BusyBox's ``cryptpw``
  and stores it; at every boot ``onu-config load`` writes admin's line of
  ``/run/shadow``, which ``/etc/shadow`` on the read-only root file system
  points to.
* The console runs ``getty`` and BusyBox's ``login``; dropbear takes the
  password as well as keys; the panel's user is ``admin``. All three check
  the hash with the C library's ``crypt()``, so there is one implementation.
  The panel also accepts a PBKDF2 hash in the store and replaces it with
  ``crypt()``'s form at the first sign-in.
* ``passwd`` on the console or over ssh and the panel's password change all
  go through ``onu-config password``.
* **The first password is the shipped firmware's.** At the first start,
  while the store holds no password, admin's password becomes that of the
  shipped firmware's administrator, which ``ponid`` reads from the shipped
  firmware's files. The factory default ``admin`` is not taken over as a
  password of its own.
* **There is no default password.** Until one is set, the panel opens on the
  page that sets it and allows nothing else; the shell says so at every
  login. A password cleared later stays cleared, and the panel asks again.
* **While none is set, ssh takes keys only**, as it does while the password
  is not known. Setting a password ends the ssh server, and procd starts it
  again with passwords allowed.
* A forgotten password is cleared from the boot loader's console, by a RAM
  boot into a shell (``rdinit=/bin/sh``) and ``onu-config unset AUTH_HASH``,
  after which the panel asks for a new one (``docs/handbook/building.rst``).
* A bench may give the console a shell without the password
  (``CONSOLE_AUTOLOGIN=admin``, ADR 0010); an image without the bench's file
  asks for it. The panel's own process runs as an account of its own, with
  which no one logs in (ADR 0011).

Consequences
============

* Whoever reaches the stick's addresses or its console and knows the
  password can do everything. While none is set, whoever opens the panel
  first sets it: set it before the stick is reachable by others.
* The console asks for a login. The bench and a person at the console log
  in as admin before typing a command; the boot's ready line still comes
  before the prompt.
* The image carries ``getty``, ``login`` and ``cryptpw`` (BusyBox) and the
  SHA-256 form of ``crypt()`` in the C library, which dropbear needs for
  password logins anyway.
* Physical access still wins: the boot loader starts anything. The password
  keeps a passer-by from a shell on the console, not someone who can replace
  the system.
* There is no second account to hand out, and no account with fewer rights.
  A need for one would be a new decision.
