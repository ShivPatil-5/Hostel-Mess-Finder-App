// React Native needs every local image to be written with require().
// 1. Put your photo in assets/photos/   (example: sai1.jpg)
// 2. Add a line below.  The name on the left must match the "photo" column in hostels.csv
export const photos = {
   'hostel1': require('../assets/photos/hostel1.png'),
   'hostel2': require('../assets/photos/hostel2.png'),
   'hostel3': require('../assets/photos/hostel3.png'),
   'hostel4': require('../assets/photos/hostel4.png'),
   'hostel5': require('../assets/photos/hostel5.png'),
   'hostel6': require('../assets/photos/hostel6.png'),

   'mess1': require('../assets/photos/mess1.png'),
   'mess2': require('../assets/photos/mess2.png'),
   'mess3': require('../assets/photos/mess3.png'),
   'mess4': require('../assets/photos/mess4.png'),
   'mess5': require('../assets/photos/mess5.png'),
   'mess6': require('../assets/photos/mess6.png'),
};
