# Memory

What a film or a list needed while it was on screen goes back once it is
gone, so Kodi's memory does not climb with each film played or list opened.
A film's audio buffers and the messages that carry its packets are kept
out of the memory Kodi's long-running threads share, which could not
shrink back after the film.

An add-on that opens a window of its own gives the window class back when
the window goes, so its module does not stay behind after the add-on ends.

A long library list is read from the database without a second copy of
the result in the client library, and each row goes as soon as it is an
item, so the list is not held twice while it is built.

The TV show, episode and music video lists free their rows the same way.
A list that has closed does not leave its items' memory behind in the view
that showed it.

An add-on that has ended hears no more of Kodi's announcements, so the
calls they queue for it do not pile up where every add-on's thread looks
each time it waits.
