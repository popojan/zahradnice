# After "The Adventure of the Dancing Men" by Arthur Conan Doyle, 1903.
# What Holmes says is mostly his.

== door
Baker Street, a wet afternoon. You have let yourself in with your old
key, and your [coat] is dripping on the mat.

Nobody comes to meet you. Down the [stairs] drifts a smell of something
burning, or of something that ought to be.

++ coat
You hang it on its peg, where it used to hang. There is still a little
chalk between your finger and thumb, from last night at the club.

== stairs
You have gone up these stairs some hundreds of times, and you have
never [counted -> seventeen] them.

The smell gets worse. At the top the sitting-room [door -> room] is
open.

++ seventeen
Seventeen. He told you so once. You see, he said, but you do not
observe. It spoiled the whole evening.

== room
Holmes is bent over a chemical vessel, in which he is brewing something
particularly malodorous. His head is sunk upon his breast. From the door
he looks like a strange, lank bird, with dull grey plumage and a black
top-knot.

[Holmes] does not turn round. There is a [fire], and beside it stands
your old [chair].

++ holmes
You wish him a good afternoon. He lifts one long finger, and goes on
watching his bubbles.

++ fire
You hold out your hands to it. It is the only thing in the room that is
glad to see you, and it has been let burn low.

-- chair
You sit down. The chair still knows your shape.

There is nothing to do now but [wait], and you have had practice.

-- wait
The coals settle. The rain gives up. A cab goes by, and does not stop.

“So, Watson,” says Holmes, suddenly, “you do not propose to invest in
South African securities?”

You have not said a word about it to anybody. [How] can he know?

== how
He wheels round upon his stool, a steaming test-tube in his hand, and a
gleam of amusement in his deep-set eyes.

“Now, Watson, confess yourself utterly taken aback.”

You can [confess] it. Or you can [deny] it.

-- confess
“I am,” you say.

“I ought to make you sign a paper to that effect. In five minutes you
will say that it is all so absurdly simple.”

You will say nothing of the kind. But he must [explain].

-- deny
It was only the smell, you say, that made you jump.

“The smell,” says Holmes, gravely, and waits. He can wait longer than
you can. Very well, let him [explain].

== explain
He puts the test-tube in its rack, and begins, with the air of a
professor addressing his class.

“When you came back from the club last night, there was [chalk] between
your left finger and thumb.”

-- chalk
“You put it there to steady the cue. So you had been playing
[billiards].”
> noticed if coat

++ noticed
You look at your hand. You had even seen it, down in the hall.

-- billiards
“You never play billiards except with [Thurston].”

-- thurston
“Four weeks ago he had an option on some South African property. It would
expire in a month, and he wished you to share it with him. But your
cheque-book is locked in my [drawer].”

-- drawer
“And you have not asked for the key. You do not propose to invest your
money in this manner.”

But how absurdly [simple]!

== simple
You have said it. You both look at the clock. It has been four minutes.

“Quite so,” says Holmes, a little nettled. “Every problem becomes very
childish when once it is explained to you. Here is an unexplained one.
See what you can make of that, friend Watson.”

He tosses a sheet of [paper] upon the table.

== paper
# python3 tools/dancing_men.py AM HERE ABE SLANEY
|\o   o  \o  \o/  o/ \o/▸\o  \o/ \o/▸ o   o  \o   o/ \o/  o
| |- /|\▸ |\  |  -|   |   |-  |   |  -|- -|\  |- /|   |  /|-
|/ \ / \ / \ / \ / \ / \ / \ | | / \ / \ / \ / \ / \ / \ / \

It is a page torn from a notebook, and the men are drawn in pencil. A few
of them hold [flags]. Some are quite [alike].

It must be the work of a [child].

++ flags
Three out of fifteen. They are not set out evenly: the second man has
one, the sixth, and the ninth.

++ alike
There is one that comes back four times, with both arms in the air. He
seems to be enjoying himself.

-- child
“Why, Holmes, it is a child's drawing.”

“Oh, that's your idea!”

What [else] should it be?

== else
“That is what Mr. Hilton Cubitt, of Ridling Thorpe Manor, Norfolk, is
very anxious to know. This little conundrum came by the first post, and
he was to follow by the next train.”

Down in the hall there is a ring at the [bell].

-- bell
“I should not be very much surprised, Watson, if this were he.”

A heavy step comes up the stairs.
> again if seventeen
> end

++ again
You find that you are counting.
